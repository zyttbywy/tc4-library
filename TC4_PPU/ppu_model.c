#include <arc_vector.h>
#include <math.h>
#include "ppu_model.h"

#if defined(PPU_MODEL_INPUT_FLOAT)
typedef float ModelInput;
#else
typedef uint8_t ModelInput;
#endif
#if defined(PPU_MODEL_INPUT_VCCM)
#define MODEL_INPUT_SPACE __vccm
#else
#define MODEL_INPUT_SPACE
#endif

void entry(const ModelInput MODEL_INPUT_SPACE *input, float __vccm *output);
#if defined(PPU_MODEL_INPUT_FLOAT) || defined(PPU_MODEL_INPUT_VCCM)
static ModelInput MODEL_INPUT_SPACE g_modelInput[PPU_MODEL_INPUT_SIZE]
    __attribute__((aligned(32)));
#endif
static float __vccm g_modelOutput[PPU_MODEL_OUTPUT_CHANNELS]
    __attribute__((aligned(32)));

void ppu_model_run(const uint8_t *input)
{
#if defined(PPU_MODEL_INPUT_FLOAT) || defined(PPU_MODEL_INPUT_VCCM)
    for (uint32_t index = 0U; index < PPU_MODEL_INPUT_SIZE; ++index)
    {
#if defined(PPU_MODEL_INPUT_FLOAT)
        g_modelInput[index] = input[index] * (1.0F / 255.0F);
#else
        g_modelInput[index] = input[index];
#endif
    }
    entry(g_modelInput, g_modelOutput);
#else
    entry(input, g_modelOutput);
#endif
}

#if PPU_MODEL_TASK == PPU_TASK_DETECTION
static bool read_box(uint32_t row, PpuDetectionBox *box)
{
    float left, top, right, bottom, score, label;
#if defined(PPU_MODEL_YOLOV8_RAW)
    const uint32_t stride = PPU_MODEL_DETECTION_ROWS;
    float centerX = g_modelOutput[row];
    float centerY = g_modelOutput[stride + row];
    float halfWidth = g_modelOutput[2U * stride + row] * 0.5F;
    float halfHeight = g_modelOutput[3U * stride + row] * 0.5F;
    left = centerX - halfWidth;
    top = centerY - halfHeight;
    right = centerX + halfWidth;
    bottom = centerY + halfHeight;
    score = 0.0F;
    label = 0.0F;
    for (uint32_t index = 0U; index < PPU_CARD_CLASS_COUNT; ++index)
    {
        float candidate = g_modelOutput[(4U + index) * stride + row];
        if (candidate > score && candidate <= 1.0F)
        {
            score = candidate;
            label = (float)index;
        }
    }
#else
    left = g_modelOutput[row * 6U];
    top = g_modelOutput[row * 6U + 1U];
    right = g_modelOutput[row * 6U + 2U];
    bottom = g_modelOutput[row * 6U + 3U];
    score = g_modelOutput[row * 6U + 4U];
    label = g_modelOutput[row * 6U + 5U];
#endif
    if (!isfinite(left) || !isfinite(top) || !isfinite(right) ||
        !isfinite(bottom) || !isfinite(score) || !isfinite(label) ||
        score < PPU_MODEL_SCORE_THRESHOLD || score > 1.0F ||
        label < 0.0F || label >= PPU_CARD_CLASS_COUNT ||
        (float)(uint16_t)label != label) return false;

    left = fmaxf(0.0F, fminf(left, PPU_MODEL_INPUT_WIDTH));
    right = fmaxf(0.0F, fminf(right, PPU_MODEL_INPUT_WIDTH));
    top = fmaxf(0.0F, fminf(top, PPU_MODEL_INPUT_HEIGHT));
    bottom = fmaxf(0.0F, fminf(bottom, PPU_MODEL_INPUT_HEIGHT));
    if ((uint16_t)right <= (uint16_t)left || (uint16_t)bottom <= (uint16_t)top) return false;
    *box = (PpuDetectionBox){(uint16_t)left, (uint16_t)top,
        (uint16_t)right - (uint16_t)left, (uint16_t)bottom - (uint16_t)top,
        (uint16_t)(score * 32767.0F + 0.5F), (uint16_t)label};
    return true;
}

#if defined(PPU_MODEL_YOLOV8_RAW)
static bool suppress_box(const PpuDetectionBox *a, const PpuDetectionBox *b)
{
    uint32_t left = a->x > b->x ? a->x : b->x;
    uint32_t top = a->y > b->y ? a->y : b->y;
    uint32_t ar = a->x + a->width, ab = a->y + a->height;
    uint32_t br = b->x + b->width, bb = b->y + b->height;
    uint32_t right = ar < br ? ar : br, bottom = ab < bb ? ab : bb;
    uint32_t overlap, combined;
    if (a->classIndex != b->classIndex || right <= left || bottom <= top)
        return false;
    overlap = (right - left) * (bottom - top);
    combined = (uint32_t)a->width * a->height + (uint32_t)b->width * b->height - overlap;
    return overlap * 100U > combined * 45U;
}
#endif
#endif

uint32_t ppu_model_read_result(PpuModelResult *result, PpuDetectionBox *boxes)
{
#if PPU_MODEL_TASK == PPU_TASK_CLASSIFICATION
    float logits[PPU_MODEL_OUTPUT_CHANNELS];
    (void)boxes;
    for (uint32_t index = 0U; index < PPU_MODEL_OUTPUT_CHANNELS; ++index)
        logits[index] = g_modelOutput[index];
    return ppu_classifier_decode(logits, PPU_MODEL_OUTPUT_CHANNELS, result) ? 1U : 0U;
#elif PPU_MODEL_TASK == PPU_TASK_BENCHMARK
    (void)boxes;
    *result = (PpuModelResult){0};
    for (uint32_t index = 0U; index < PPU_MODEL_OUTPUT_CHANNELS; index += 31U)
        result->outputSample += g_modelOutput[index];
    return 0U;
#else
    uint32_t count = 0U;
    *result = (PpuModelResult){0};
#if defined(PPU_MODEL_YOLOV8_RAW)
    while (count < PPU_MAX_DETECTIONS)
    {
        PpuDetectionBox best = {0};
        for (uint32_t row = 0U; row < PPU_MODEL_DETECTION_ROWS; ++row)
        {
            PpuDetectionBox box;
            uint32_t index;
            if (!read_box(row, &box) || box.scoreQ15 <= best.scoreQ15) continue;
            for (index = 0U; index < count; ++index)
                if (suppress_box(&box, &boxes[index])) break;
            if (index == count) best = box;
        }
        if (best.scoreQ15 == 0U) break;
        boxes[count++] = best;
    }
#else
    for (uint32_t row = 0U; row < PPU_MODEL_DETECTION_ROWS; ++row)
    {
        PpuDetectionBox box;
        uint32_t position = count;
        if (!read_box(row, &box)) continue;
        if (position == PPU_MAX_DETECTIONS) --position;
        if (count == PPU_MAX_DETECTIONS && box.scoreQ15 <= boxes[position].scoreQ15) continue;
        while (position > 0U && box.scoreQ15 > boxes[position - 1U].scoreQ15)
        {
            boxes[position] = boxes[position - 1U];
            --position;
        }
        boxes[position] = box;
        if (count < PPU_MAX_DETECTIONS) ++count;
    }
#endif
    return count;
#endif
}
