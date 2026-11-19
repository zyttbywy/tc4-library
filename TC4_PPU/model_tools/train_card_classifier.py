from __future__ import annotations

import argparse
import copy
import random
from pathlib import Path

import numpy as np
import onnx
import onnxruntime as ort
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
from PIL import Image
from torch import nn
from torch.utils.data import DataLoader
from torchvision import datasets, transforms


IMAGE_SIZE = 96
CLASS_COUNT = 6
OUTPUT_CHANNELS = 8
SEED = 20260808


class CardClassifier(nn.Module):
    def __init__(self) -> None:
        super().__init__()
        self.features = nn.Sequential(
            nn.Conv2d(3, 8, 3, padding=1),
            nn.ReLU6(inplace=False),
            nn.MaxPool2d(2),
            nn.Conv2d(8, 16, 3, padding=1),
            nn.ReLU6(inplace=False),
            nn.MaxPool2d(2),
            nn.Conv2d(16, 24, 3, padding=1),
            nn.ReLU6(inplace=False),
            nn.MaxPool2d(2),
            nn.Conv2d(24, 32, 3, padding=1),
            nn.ReLU6(inplace=False),
            nn.MaxPool2d(2),
        )
        # 96 -> 48 -> 24 -> 12 -> 6. Eight output channels are used so the
        # last vector can be padded for the PPU; channels 6 and 7 are ignored.
        self.head = nn.Conv2d(32, OUTPUT_CHANNELS, IMAGE_SIZE // 16)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        return self.head(self.features(x)).flatten(1)


def seed_everything() -> None:
    random.seed(SEED)
    np.random.seed(SEED)
    torch.manual_seed(SEED)


def make_transforms() -> tuple[transforms.Compose, transforms.Compose]:
    train = transforms.Compose(
        [
            transforms.Resize((IMAGE_SIZE, IMAGE_SIZE)),
            transforms.RandomAffine(
                degrees=4,
                translate=(0.04, 0.04),
                scale=(0.94, 1.06),
                fill=1.0,
            ),
            transforms.ToTensor(),
        ]
    )
    validation = transforms.Compose(
        [transforms.Resize((IMAGE_SIZE, IMAGE_SIZE)), transforms.ToTensor()]
    )
    return train, validation


def evaluate(model: nn.Module, loader: DataLoader, device: torch.device) -> float:
    model.eval()
    correct = 0
    total = 0
    with torch.no_grad():
        for images, labels in loader:
            logits = model(images.to(device))[:, :CLASS_COUNT]
            correct += int((logits.argmax(1).cpu() == labels).sum())
            total += labels.numel()
    return 100.0 * correct / max(total, 1)


def train_model(data_root: Path, output: Path, epochs: int) -> None:
    seed_everything()
    train_transform, validation_transform = make_transforms()
    train_set = datasets.ImageFolder(data_root / "train", transform=train_transform)
    validation_set = datasets.ImageFolder(
        data_root / "val", transform=validation_transform
    )
    if train_set.classes != validation_set.classes:
        raise RuntimeError("train/val class order differs")
    if len(train_set.classes) != CLASS_COUNT:
        raise RuntimeError(f"expected {CLASS_COUNT} classes, got {train_set.classes}")

    device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
    train_loader = DataLoader(train_set, batch_size=16, shuffle=True, num_workers=0)
    validation_loader = DataLoader(
        validation_set, batch_size=32, shuffle=False, num_workers=0
    )
    model = CardClassifier().to(device)
    optimizer = torch.optim.Adam(model.parameters(), lr=0.002, weight_decay=1e-4)
    scheduler = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, epochs)
    criterion = nn.CrossEntropyLoss()
    best_accuracy = -1.0
    best_state: dict[str, torch.Tensor] | None = None

    print(f"device={device} train={len(train_set)} val={len(validation_set)}")
    print(f"classes={train_set.classes}")
    for epoch in range(epochs):
        model.train()
        total_loss = 0.0
        for images, labels in train_loader:
            optimizer.zero_grad(set_to_none=True)
            logits = model(images.to(device))[:, :CLASS_COUNT]
            loss = criterion(logits, labels.to(device))
            loss.backward()
            optimizer.step()
            total_loss += float(loss.detach())
        scheduler.step()
        accuracy = evaluate(model, validation_loader, device)
        if accuracy > best_accuracy:
            best_accuracy = accuracy
            best_state = copy.deepcopy(model.state_dict())
        if epoch == 0 or (epoch + 1) % 10 == 0 or epoch + 1 == epochs:
            print(
                f"epoch={epoch + 1:03d}/{epochs} "
                f"loss={total_loss / max(len(train_loader), 1):.4f} "
                f"val={accuracy:.1f}% best={best_accuracy:.1f}%"
            )

    if best_state is None:
        raise RuntimeError("training produced no model")
    model.load_state_dict(best_state)
    model = model.cpu().eval()
    output.parent.mkdir(parents=True, exist_ok=True)
    torch.save(
        {"state_dict": model.state_dict(), "classes": train_set.classes},
        output.with_suffix(".pt"),
    )
    dummy = torch.zeros(1, 3, IMAGE_SIZE, IMAGE_SIZE)
    torch.onnx.export(
        model,
        dummy,
        output,
        input_names=["input"],
        output_names=["logits"],
        opset_version=13,
        do_constant_folding=True,
        dynamo=False,
    )
    onnx.checker.check_model(onnx.load(output))
    (output.parent / "card_classes.txt").write_text(
        "\n".join(train_set.classes) + "\n", encoding="ascii"
    )
    print(f"best_val={best_accuracy:.1f}%")
    print(f"float_model={output}")


class ImageCalibrationReader(CalibrationDataReader):
    def __init__(self, paths: list[Path], input_name: str) -> None:
        self.paths = paths
        self.input_name = input_name
        self.index = 0

    def get_next(self):
        if self.index >= len(self.paths):
            return None
        with Image.open(self.paths[self.index]) as image:
            gray = np.asarray(image.convert("L").resize((IMAGE_SIZE, IMAGE_SIZE)))
        self.index += 1
        rgb = np.repeat(gray[None, :, :], 3, axis=0).astype(np.float32) / 255.0
        return {self.input_name: rgb[None, ...]}

    def rewind(self):
        self.index = 0


def patch_uint8_input(model_path: Path, output_path: Path) -> None:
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
        if node.op_type == "DequantizeLinear" and node.input[0] == quantize_node.output[0]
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
    scale_name = "__card_input_scale__"
    zero_name = "__card_input_zero_point__"
    graph.initializer.append(numpy_helper.from_array(np.asarray(1.0 / 255.0, dtype=np.float32), scale_name))
    graph.initializer.append(numpy_helper.from_array(np.asarray(0, dtype=np.uint8), zero_name))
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
    graph.input[0].type.tensor_type.elem_type = TensorProto.UINT8
    graph.input[0].type.tensor_type.shape.dim[0].dim_value = 1
    graph.input[0].type.tensor_type.shape.dim[0].ClearField("dim_param")
    onnx.checker.check_model(model)
    onnx.save(model, output_path)


def quantize_model(float_model: Path, output_model: Path, data_root: Path) -> None:
    preprocessed = output_model.with_name(output_model.stem + "_preprocessed.onnx")
    temporary = output_model.with_name(output_model.stem + "_qdq.onnx")
    quant_pre_process(str(float_model), str(preprocessed))
    model = onnx.load(preprocessed)
    input_name = model.graph.input[0].name
    paths = sorted((data_root / "train").glob("*/*.png"))
    quantize_static(
        str(preprocessed),
        str(temporary),
        ImageCalibrationReader(paths, input_name),
        quant_format=QuantFormat.QDQ,
        activation_type=QuantType.QInt8,
        weight_type=QuantType.QInt8,
        calibrate_method=CalibrationMethod.MinMax,
        extra_options={"UseQDQContribOps": True},
    )
    patch_uint8_input(temporary, output_model)
    preprocessed.unlink(missing_ok=True)
    temporary.unlink(missing_ok=True)
    print(f"quantized_model={output_model}")


def validate_quantized_model(model_path: Path, data_root: Path) -> None:
    session = ort.InferenceSession(str(model_path), providers=["CPUExecutionProvider"])
    input_name = session.get_inputs()[0].name
    class_names = sorted(path.name for path in (data_root / "val").iterdir() if path.is_dir())
    confusion = np.zeros((CLASS_COUNT, CLASS_COUNT), dtype=np.int32)
    confidences: list[float] = []
    for expected, class_name in enumerate(class_names):
        for path in sorted((data_root / "val" / class_name).glob("*.png")):
            with Image.open(path) as image:
                gray = np.asarray(image.convert("L").resize((IMAGE_SIZE, IMAGE_SIZE)))
            tensor = np.repeat(gray[None, :, :], 3, axis=0)[None, ...].astype(np.uint8)
            logits = session.run(None, {input_name: tensor})[0].reshape(-1)[:CLASS_COUNT]
            shifted = logits - logits.max()
            probabilities = np.exp(shifted) / np.exp(shifted).sum()
            predicted = int(probabilities.argmax())
            confusion[expected, predicted] += 1
            confidences.append(float(probabilities[predicted]))
    correct = int(np.trace(confusion))
    total = int(confusion.sum())
    print(f"quantized_val={100.0 * correct / max(total, 1):.1f}% ({correct}/{total})")
    print(f"confidence_range={min(confidences):.4f}-{max(confidences):.4f}")
    print("confusion=")
    print(confusion)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--epochs", type=int, default=180)
    args = parser.parse_args()
    float_model = args.output_dir / "card_classifier.onnx"
    train_model(args.data, float_model, args.epochs)
    quantized_model = args.output_dir / "card_classifier_int8.onnx"
    quantize_model(float_model, quantized_model, args.data)
    validate_quantized_model(quantized_model, args.data)


if __name__ == "__main__":
    main()
