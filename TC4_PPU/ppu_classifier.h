#ifndef PPU_CLASSIFIER_H
#define PPU_CLASSIFIER_H

#include <stdbool.h>
#include <stdint.h>
#include "../TC4/Devices/Ppu/ppu_model_config.h"

typedef struct
{
    uint32_t classIndex;
    uint32_t scoreQ15;
    float margin;
    float outputSample;
} PpuModelResult;

/* This score is a fast-sigmoid mapping of the top-two margin, not softmax. */
bool ppu_classifier_decode(const float *logits, uint32_t count,
                           PpuModelResult *result);

#endif
