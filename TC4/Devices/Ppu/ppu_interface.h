#ifndef PPU_INTERFACE_H
#define PPU_INTERFACE_H

#include "Ifx_Types.h"
#include "Devices/Ppu/ppu_protocol.h"

typedef struct
{
    uint32 heartbeat;
    uint32 magic;
    uint32 runCount;
    uint32 lastCycles;
    uint32 minCycles;
    uint32 maxCycles;
    float32 inferenceMs;
    float32 fps;
    float32 outputChecksum;
    uint32 submittedFrames;
    uint32 droppedFrames;
    uint32 resultGeneration;
    uint32 resultSequence;
    uint32 resultCount;
    uint32 activeSlot;
} PpuBenchmarkStatus;

typedef struct
{
    uint32 sequence;
    uint8 count;
    PpuDetectionBox boxes[PPU_MAX_DETECTIONS];
} PpuInferenceResult;

typedef struct
{
    uint32 sequence;
    uint8 classIndex;
    uint8 confidence;
    uint16 scoreQ15;
    float32 margin;
} PpuClassificationResult;

boolean ppu_interface_start(void);
boolean ppu_interface_model_ready(void);
boolean ppu_interface_submit_image(const uint16 *image, uint16 width, uint16 height,
                                   uint16 stride, boolean swapBytes, uint32 *sequence);
boolean ppu_interface_read_model_result(uint32 sequence, PpuInferenceResult *detections,
                                       PpuClassificationResult *classification);
uint32 ppu_interface_heartbeat(void);
boolean ppu_interface_benchmark_read(PpuBenchmarkStatus *status);
boolean ppu_interface_submit_rgb565(const uint16 *image,
                                    uint16 width,
                                    uint16 height);
boolean ppu_interface_result_read(PpuInferenceResult *result);
boolean ppu_interface_submit_binary_mask(const uint8 *mask,
                                         uint16 width,
                                         uint16 height);
boolean ppu_interface_classification_read(PpuClassificationResult *result);

#endif
