#include "Devices/Ppu/ppu_vision.h"

static uint32 pendingSequence;
static uint16 sourceWidth, sourceHeight;

PpuVisionStatus ppu_vision_init(void)
{
    if (pendingSequence != 0U) return PPU_VISION_BUSY;
    return (ppu_interface_model_ready() || ppu_interface_start()) ?
           PPU_VISION_OK : PPU_VISION_NOT_READY;
}

PpuVisionStatus ppu_vision_submit(const uint16 *image, uint16 width, uint16 height,
                                 uint16 stride, boolean swapBytes)
{
    if (image == NULL_PTR || width == 0U || height == 0U || stride < width)
        return PPU_VISION_BAD_IMAGE;
    if (!ppu_interface_model_ready()) return PPU_VISION_NOT_READY;
    if (pendingSequence != 0U) return PPU_VISION_BUSY;
    if (!ppu_interface_submit_image(image, width, height, stride, swapBytes, &pendingSequence))
        return PPU_VISION_BUSY;
    sourceWidth = width;
    sourceHeight = height;
    return PPU_VISION_OK;
}

PpuVisionStatus ppu_vision_poll(PpuVisionResult *result)
{
    uint32 index;
    if (!ppu_interface_model_ready())
    {
        pendingSequence = 0U;
        return PPU_VISION_NOT_READY;
    }
    if (result == NULL_PTR) return PPU_VISION_INVALID_OUTPUT;
    if (pendingSequence == 0U ||
        !ppu_interface_read_model_result(pendingSequence, &result->detections, &result->classification))
        return PPU_VISION_PENDING;
    pendingSequence = 0U;
    result->task = PPU_MODEL_TASK;
    if (result->task == PPU_TASK_CLASSIFICATION)
        return result->classification.classIndex == 255U ? PPU_VISION_INVALID_OUTPUT : PPU_VISION_OK;

    for (index = 0U; index < result->detections.count; ++index)
    {
        PpuDetectionBox *box = &result->detections.boxes[index];
        uint32 right = ((uint32)(box->x + box->width) * sourceWidth +
                        PPU_MODEL_INPUT_WIDTH - 1U) / PPU_MODEL_INPUT_WIDTH;
        uint32 bottom = ((uint32)(box->y + box->height) * sourceHeight +
                         PPU_MODEL_INPUT_HEIGHT - 1U) / PPU_MODEL_INPUT_HEIGHT;
        box->x = (uint16)((uint32)box->x * sourceWidth / PPU_MODEL_INPUT_WIDTH);
        box->y = (uint16)((uint32)box->y * sourceHeight / PPU_MODEL_INPUT_HEIGHT);
        box->width = (uint16)(right - box->x);
        box->height = (uint16)(bottom - box->y);
    }
    return PPU_VISION_OK;
}
