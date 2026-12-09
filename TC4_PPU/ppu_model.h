#ifndef PPU_MODEL_H
#define PPU_MODEL_H

#include "../TC4/Devices/Ppu/ppu_protocol.h"
#include "ppu_classifier.h"

/* Model-specific adapter. input is exactly PPU_MODEL_INPUT_SIZE uint8 bytes. */
/* Single caller, one inference at a time. run() owns the generated output. */
void ppu_model_run(const uint8_t *input);
uint32_t ppu_model_read_result(PpuModelResult *result, PpuDetectionBox *boxes);

#endif
