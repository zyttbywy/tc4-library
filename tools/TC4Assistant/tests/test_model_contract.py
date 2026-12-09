from pathlib import Path
import sys
import unittest

import onnx
from onnx import numpy_helper
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "model_tools"))
from model_contract import ModelContract, load_contract
from check_model import generated_memory, validate_model


ROOT = Path(__file__).resolve().parents[3]
PPU_ROOT = ROOT / "TC4_PPU"
CLASSES = ROOT / "model/tc4_character64_labels.txt"
CONFIG = ROOT / "TC4/Devices/Ppu/ppu_model_config.h"


class ModelChecks(unittest.TestCase):
    def setUp(self):
        self.model = onnx.load(CLASSES.with_name("tc4_character80wide_int8.onnx"))
        self.contract = load_contract(CONFIG, CLASSES)

    def test_reference_classifiers_and_active_memory(self):
        for size, filename in ((64, "tc4_character64_int8.onnx"),
                               (80, "tc4_character80wide_int8.onnx")):
            with self.subTest(size=size):
                model = onnx.load(CLASSES.with_name(filename))
                contract = ModelContract(size, size, 3, 10, self.contract.classes)
                report = validate_model(model, contract)
                self.assertEqual(report["operators"]["Conv"], 5)
                self.assertEqual(len(report["classes"]), 10)
        validate_model(self.model, self.contract)
        self.assertTrue(generated_memory(PPU_ROOT / "model.c"))

    def test_reject_dynamic_input(self):
        self.model.graph.input[0].type.tensor_type.shape.dim[0].dim_param = "batch"
        with self.assertRaises((ValueError, onnx.checker.ValidationError)):
            validate_model(self.model, self.contract)

    def test_reject_wrong_output(self):
        self.model.graph.output[0].type.tensor_type.shape.dim[1].dim_value = 6
        with self.assertRaises(ValueError):
            validate_model(self.model, self.contract)

    def test_reject_wrong_quantization(self):
        for value in self.model.graph.initializer:
            if value.name == "input_scale":
                value.CopyFrom(numpy_helper.from_array(np.array(1.0, dtype=np.float32), value.name))
        with self.assertRaises(ValueError):
            validate_model(self.model, self.contract)


if __name__ == "__main__":
    unittest.main()
