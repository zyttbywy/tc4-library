"""Read the model interface shared by TriCore, PPU and training tools."""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
import re

@dataclass(frozen=True)
class ModelContract:
    width: int
    height: int
    channels: int
    output_channels: int
    classes: tuple[str, ...]

    @property
    def input_shape(self) -> tuple[int, ...]:
        return (1, self.channels, self.height, self.width)

    @property
    def output_shape(self) -> tuple[int, ...]:
        return (1, self.output_channels)


def load_contract(config: Path, classes_path: Path) -> ModelContract:
    source = config.read_text(encoding="utf-8")

    def value(name: str) -> int:
        match = re.search(r"^#define\s+" + re.escape(name) + r"\s+\((\d+)U?\)", source, re.M)
        if not match:
            raise ValueError(f"Missing numeric model setting: {name}")
        return int(match.group(1))

    classes = tuple(line.strip() for line in classes_path.read_text(encoding="utf-8").splitlines() if line.strip())
    if len(classes) != value("PPU_CARD_CLASS_COUNT") or len(set(classes)) != len(classes):
        raise ValueError("Class names/count disagree with shared model configuration")
    contract = ModelContract(value("PPU_MODEL_INPUT_WIDTH"), value("PPU_MODEL_INPUT_HEIGHT"),
                             value("PPU_MODEL_INPUT_CHANNELS"), value("PPU_MODEL_OUTPUT_CHANNELS"), classes)
    if min(contract.input_shape) <= 0 or not 2 <= len(classes) <= contract.output_channels:
        raise ValueError("Invalid classifier interface")
    return contract
