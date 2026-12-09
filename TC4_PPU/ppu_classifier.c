#include "ppu_classifier.h"
#include <math.h>

bool ppu_classifier_decode(const float *logits, uint32_t count,
                           PpuModelResult *result)
{
    uint32_t best = 0U;
    uint32_t second = 1U;
    uint32_t index;
    float margin;

    if (result == (PpuModelResult *)0) return false;
    result->classIndex = 0U;
    result->scoreQ15 = 0U;
    result->margin = 0.0F;
    result->outputSample = 0.0F;
    if ((logits == (const float *)0) || (count < PPU_CARD_CLASS_COUNT))
        return false;
    for (index = 0U; index < PPU_CARD_CLASS_COUNT; ++index)
        if (!isfinite(logits[index])) return false;

    if (logits[second] > logits[best])
    {
        best = 1U;
        second = 0U;
    }
    for (index = 2U; index < PPU_CARD_CLASS_COUNT; ++index)
    {
        if (logits[index] > logits[best])
        {
            second = best;
            best = index;
        }
        else if (logits[index] > logits[second]) second = index;
    }
    margin = logits[best] - logits[second];
    if (!isfinite(margin)) return false;
    result->classIndex = best;
    result->margin = margin;
    result->scoreQ15 = (uint32_t)((0.5F + 0.5F * margin / (1.0F + margin)) *
                                 32767.0F + 0.5F);
    /* Preserve the existing diagnostic field's value: sample of logit[0]. */
    result->outputSample = logits[0];
    return true;
}
