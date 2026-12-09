"""Check the current classifier interface; this is NOT an ONNX-to-C converter."""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re

import numpy as np
import onnx
from onnx import TensorProto, numpy_helper

from model_contract import ModelContract, load_contract

# These are the operators present in the verified classifier, not a claim about
# every operator supported by every version of the external ONNX2C converter.
VERIFIED_OPERATORS = {"Conv", "MaxPool", "Flatten", "QuantizeLinear", "DequantizeLinear"}


def tensor_shape(value) -> tuple[int, ...]:
    dimensions = value.type.tensor_type.shape.dim
    if not dimensions or any(d.dim_param or not d.HasField("dim_value") or d.dim_value <= 0 for d in dimensions):
        raise ValueError("Dynamic or missing tensor dimensions are outside the current interface")
    return tuple(d.dim_value for d in dimensions)


def validate_model(model, contract: ModelContract) -> dict:
    onnx.checker.check_model(model)
    if len(model.graph.input) != 1 or len(model.graph.output) != 1:
        raise ValueError("Current adapter requires exactly one input and one output")
    source, output = model.graph.input[0], model.graph.output[0]
    if source.type.tensor_type.elem_type != TensorProto.UINT8 or tensor_shape(source) != contract.input_shape:
        raise ValueError(f"Expected uint8 NCHW input {contract.input_shape}")
    if output.type.tensor_type.elem_type != TensorProto.FLOAT or tensor_shape(output) != contract.output_shape:
        raise ValueError(f"Expected float logits output {contract.output_shape}")
    operators = Counter(node.op_type for node in model.graph.node)
    unknown = sorted(set(operators) - VERIFIED_OPERATORS)
    unverified_domains = sorted({(node.domain, node.op_type) for node in model.graph.node
                                if node.domain not in ("", "ai.onnx") and
                                (node.domain, node.op_type) not in {
                                    ("com.microsoft", "QuantizeLinear"),
                                    ("com.microsoft", "DequantizeLinear")}})
    if unknown or unverified_domains:
        raise ValueError(f"Graph exceeds the currently verified operator profile: {unknown}, {unverified_domains}; check the converter before extending the adapter")
    entry_nodes = [node for node in model.graph.node if node.op_type == "DequantizeLinear" and node.input[0] == source.name]
    if len(entry_nodes) != 1:
        raise ValueError("Expected the current uint8-input DequantizeLinear quantization convention")
    parameters = {value.name: numpy_helper.to_array(value) for value in model.graph.initializer}
    node = entry_nodes[0]
    scale = parameters.get(node.input[1])
    zero = parameters.get(node.input[2]) if len(node.input) > 2 else None
    if scale is None or scale.dtype != np.float32 or scale.size != 1 or not np.isclose(float(scale.reshape(-1)[0]), 1 / 255, rtol=1e-5):
        raise ValueError("Input quantization scale must be 1/255 for the current host preprocessing")
    if zero is None or zero.dtype != np.uint8 or zero.size != 1 or int(zero.reshape(-1)[0]) != 0:
        raise ValueError("Input quantization zero point must be 0")
    return {"input": {"name": source.name, "dtype": "uint8", "layout": "NCHW", "shape": contract.input_shape},
            "output": {"name": output.name, "dtype": "float32", "shape": contract.output_shape},
            "classes": contract.classes, "operators": dict(operators),
            "scope": "Interface/profile check only; conversion, numerical equivalence and final linker memory fit still require validation."}


def generated_memory(path: Path) -> list[dict]:
    text = path.read_text(encoding="utf-8")
    if not re.search(r"\bvoid\s+entry\s*\(", text):
        raise ValueError("Generated C has no entry() function expected by ppu_model.c")
    result = []
    for name, capacity, used in re.findall(r"//Memory\s+(\w+)\s+size=(\d+)\s+used=(\d+)", text):
        capacity, used = int(capacity), int(used)
        if used > capacity:
            raise ValueError(f"Generated model memory budget exceeded: {name} {used}/{capacity}")
        result.append({"name": name, "capacity": capacity, "used": used, "free": capacity - used})
    if not result:
        raise ValueError("No ONNX2C memory report comments found; review the generated model and conversion report")
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    root = Path(__file__).resolve().parents[3]
    parser.add_argument("--onnx", type=Path, default=root / "model/tc4_character80wide_int8.onnx")
    parser.add_argument("--config", type=Path, default=root / "TC4/Devices/Ppu/ppu_model_config.h")
    parser.add_argument("--labels", type=Path, default=root / "model/tc4_character64_labels.txt")
    parser.add_argument("--generated-c", type=Path, help="Optional generated C: inspect entry() and reported memory use, not numerical equivalence")
    args = parser.parse_args()
    report = validate_model(onnx.load(args.onnx), load_contract(args.config, args.labels))
    report["onnx_sha256"] = hashlib.sha256(args.onnx.read_bytes()).hexdigest()
    if args.generated_c:
        report["generated_memory"] = generated_memory(args.generated_c)
        report["generated_c_sha256"] = hashlib.sha256(args.generated_c.read_bytes()).hexdigest()
    print(json.dumps(report, indent=2, ensure_ascii=True))


if __name__ == "__main__":
    main()
