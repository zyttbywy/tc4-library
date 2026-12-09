#include "../../TC4_PPU/ppu_classifier.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void)
{
    PpuModelResult result;
    float scores[PPU_CARD_CLASS_COUNT + 2U] = { 0.0F, 1.0F, 4.0F, 2.0F };
    const uint32_t count = PPU_CARD_CLASS_COUNT + 2U;
    scores[PPU_CARD_CLASS_COUNT] = 1.0e20F;
    scores[PPU_CARD_CLASS_COUNT + 1U] = 1.0e20F;
    assert(ppu_classifier_decode(scores, count, &result));
    assert(result.classIndex == 2U && result.margin == 2.0F);
    assert(result.scoreQ15 > 27000U && result.scoreQ15 < 27500U);
    assert(result.outputSample == 0.0F);
    scores[0] = 4.0F;
    assert(ppu_classifier_decode(scores, count, &result));
    assert(result.classIndex == 0U && result.margin == 0.0F && result.scoreQ15 == 16384U);
    assert(!ppu_classifier_decode(scores, PPU_CARD_CLASS_COUNT - 1U, &result));
    assert(!ppu_classifier_decode((const float *)0, count, &result));
    assert(!ppu_classifier_decode(scores, count, (PpuModelResult *)0));
    scores[1] = NAN;
    assert(!ppu_classifier_decode(scores, count, &result));
    assert(result.scoreQ15 == 0U);
    puts("PASS: classifier ranking, padding, score and invalid-input behavior");
    return 0;
}
