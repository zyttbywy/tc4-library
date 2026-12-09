#ifndef PPU_VISION_H
#define PPU_VISION_H

#include "Devices/Ppu/ppu_interface.h"

typedef enum
{
    PPU_VISION_OK, PPU_VISION_PENDING, PPU_VISION_BUSY,
    PPU_VISION_NOT_READY, PPU_VISION_BAD_IMAGE, PPU_VISION_INVALID_OUTPUT
} PpuVisionStatus;

typedef struct
{
    PpuClassificationResult classification;
    PpuInferenceResult detections; /* Coordinates in the original image. */
    uint8 task;
} PpuVisionResult;

/* Call from one main-core task. This API owns one pending frame at a time.
 * Initialize after the MCU startup code has initialized the system clocks.
 * Do not mix this API with legacy frame submissions in the same application.
 */
PpuVisionStatus ppu_vision_init(void);
/* Input is copied before returning. Stride is in uint16 pixels. */
PpuVisionStatus ppu_vision_submit(const uint16 *image, uint16 width, uint16 height,
                                 uint16 stride, boolean swapBytes);
/* Poll from the main loop. An empty detection result is a successful result. */
PpuVisionStatus ppu_vision_poll(PpuVisionResult *result);

#endif
