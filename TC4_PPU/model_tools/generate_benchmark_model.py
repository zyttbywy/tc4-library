from pathlib import Path

import numpy as np
import onnx
import torch
from onnx import TensorProto, numpy_helper
from onnxruntime.quantization import (
    CalibrationDataReader,
    CalibrationMethod,
    QuantFormat,
    QuantType,
    quant_pre_process,
    quantize_static,
)
from torch import nn


INPUT_SIZE = 120
GRID_SIZE = INPUT_SIZE // 16
NUM_ANCHORS = 3
DETECTION_CHANNELS = NUM_ANCHORS * 5
# onnx2c's optimized PPU convolution emits eight output channels per vector.
# The final channel is padding and is ignored by the detector decoder.
OUTPUT_CHANNELS = 16
CALIBRATION_BATCHES = 24

ROOT = Path(__file__).resolve().parent.parent
FLOAT_MODEL = ROOT / "yolo3_nano_benchmark.onnx"
PREPROCESSED_MODEL = ROOT / "_yolo3_nano_preprocessed.onnx"
QDQ_MODEL = ROOT / "_yolo3_nano_qdq.onnx"
QUANTIZED_MODEL = ROOT / "yolo3_nano_benchmark_int8.onnx"


class PpuConvBlock(nn.Sequential):
    def __init__(self, in_channels, out_channels):
        super().__init__(
            nn.Conv2d(
                in_channels,
                out_channels,
                kernel_size=3,
                stride=1,
                padding=1,
                bias=True,
            ),
            nn.ReLU6(inplace=False),
            nn.MaxPool2d(kernel_size=2, stride=2),
        )


class PpuVectorDetectorBenchmark(nn.Module):
    """Class-free detector restricted to onnx2c's vectorized PPU kernels."""

    def __init__(self):
        super().__init__()
        self.features = nn.Sequential(
            PpuConvBlock(3, 8),
            PpuConvBlock(8, 16),
            PpuConvBlock(16, 24),
            PpuConvBlock(24, 32),
        )
        self.detect = nn.Conv2d(
            32,
            OUTPUT_CHANNELS,
            kernel_size=3,
            stride=1,
            padding=1,
            bias=True,
        )

    def forward(self, x):
        return self.detect(self.features(x))


class RandomCalibrationReader(CalibrationDataReader):
    def __init__(self, input_name):
        rng = np.random.default_rng(20260806)
        self.samples = []
        for _ in range(CALIBRATION_BATCHES):
            pixels = rng.integers(
                0,
                256,
                size=(1, 3, INPUT_SIZE, INPUT_SIZE),
                dtype=np.uint8,
            )
            normalized = pixels.astype(np.float32) / 255.0 - (128.0 / 255.0)
            self.samples.append({input_name: normalized})
        self.index = 0

    def get_next(self):
        if self.index >= len(self.samples):
            return None
        sample = self.samples[self.index]
        self.index += 1
        return sample

    def rewind(self):
        self.index = 0


def export_float_model():
    torch.manual_seed(20260806)
    model = PpuVectorDetectorBenchmark().eval()
    dummy = torch.zeros(1, 3, INPUT_SIZE, INPUT_SIZE, dtype=torch.float32)

    with torch.no_grad():
        output = model(dummy)
    expected_shape = (1, OUTPUT_CHANNELS, GRID_SIZE, GRID_SIZE)
    if tuple(output.shape) != expected_shape:
        raise RuntimeError(f"unexpected output shape {tuple(output.shape)}")

    torch.onnx.export(
        model,
        dummy,
        FLOAT_MODEL,
        input_names=["input"],
        output_names=["output"],
        opset_version=13,
        do_constant_folding=True,
        dynamo=False,
    )
    onnx.checker.check_model(onnx.load(FLOAT_MODEL))
    parameter_count = sum(parameter.numel() for parameter in model.parameters())
    print(f"float model: {FLOAT_MODEL}")
    print(f"parameters: {parameter_count}")
    print(f"output: {expected_shape}")
    print(f"detection channels: {DETECTION_CHANNELS} + 1 padding channel")


def patch_uint8_input(model_path):
    model = onnx.load(model_path)
    graph = model.graph
    input_name = graph.input[0].name
    quantize_node = next(
        node
        for node in graph.node
        if node.op_type == "QuantizeLinear" and node.input[0] == input_name
    )
    dequantize_node = next(
        node
        for node in graph.node
        if node.op_type == "DequantizeLinear"
        and node.input[0] == quantize_node.output[0]
    )

    obsolete = {
        quantize_node.input[1],
        quantize_node.input[2],
        dequantize_node.input[1],
        dequantize_node.input[2],
    }
    for index in range(len(graph.initializer) - 1, -1, -1):
        if graph.initializer[index].name in obsolete:
            del graph.initializer[index]

    scale_name = "__benchmark_input_scale__"
    zero_name = "__benchmark_input_zero_point__"
    graph.initializer.append(
        numpy_helper.from_array(np.asarray(1.0 / 255.0, dtype=np.float32), scale_name)
    )
    graph.initializer.append(
        numpy_helper.from_array(np.asarray(128, dtype=np.uint8), zero_name)
    )
    dequantize_node.input[0] = input_name
    dequantize_node.input[1] = scale_name
    dequantize_node.input[2] = zero_name
    for attribute in list(dequantize_node.attribute):
        if attribute.name == "axis":
            dequantize_node.attribute.remove(attribute)

    graph.node.remove(quantize_node)
    for value_info in list(graph.value_info):
        if value_info.name == quantize_node.output[0]:
            graph.value_info.remove(value_info)

    tensor_type = graph.input[0].type.tensor_type
    tensor_type.elem_type = TensorProto.UINT8
    tensor_type.shape.dim[0].dim_value = 1
    onnx.checker.check_model(model)
    onnx.save(model, QUANTIZED_MODEL)


def quantize_model():
    quant_pre_process(str(FLOAT_MODEL), str(PREPROCESSED_MODEL))
    model = onnx.load(PREPROCESSED_MODEL)
    input_name = model.graph.input[0].name
    quantize_static(
        model_input=str(PREPROCESSED_MODEL),
        model_output=str(QDQ_MODEL),
        calibration_data_reader=RandomCalibrationReader(input_name),
        quant_format=QuantFormat.QDQ,
        activation_type=QuantType.QInt8,
        weight_type=QuantType.QInt8,
        calibrate_method=CalibrationMethod.MinMax,
        extra_options={"UseQDQContribOps": True},
    )
    patch_uint8_input(QDQ_MODEL)
    print(f"quantized model: {QUANTIZED_MODEL}")

    for temporary in (PREPROCESSED_MODEL, QDQ_MODEL):
        temporary.unlink(missing_ok=True)


if __name__ == "__main__":
    export_float_model()
    quantize_model()
