#ifndef PPU_PROTOCOL_H
#define PPU_PROTOCOL_H

#include <stdint.h>
#include "ppu_model_config.h"

#define PPU_SHARED_MAGIC        (0x50505543U)
#define PPU_INPUT_SLOT_COUNT    (2U)
#define PPU_MAX_DETECTIONS      (3U)

#define PPU_SLOT_EMPTY          (0U)
#define PPU_SLOT_READY          (1U)
#define PPU_SLOT_BUSY           (2U)
#define PPU_NO_ACTIVE_SLOT      (0xFFFFFFFFU)

typedef struct
{
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
    uint16_t scoreQ15;
    uint16_t classIndex;
} PpuDetectionBox;

typedef struct
{
    uint32_t state;
    uint32_t sequence;
    uint8_t input[PPU_MODEL_INPUT_SIZE];
} PpuInputSlot;

typedef struct
{
    uint32_t heartbeat;
    uint32_t magic;
    uint32_t runCount;
    uint32_t lastCycles;
    uint32_t minCycles;
    uint32_t maxCycles;
    float inferenceMs;
    float fps;
    float outputChecksum;
    uint32_t submittedFrames;
    uint32_t droppedFrames;
    uint32_t resultGeneration;
    uint32_t resultSequence;
    uint32_t resultCount;
    uint32_t activeSlot;
    uint32_t resultClass;
    uint32_t resultScoreQ15;
    float resultMargin;
    PpuDetectionBox boxes[PPU_MAX_DETECTIONS];
    uint32_t modelContract;
    PpuInputSlot slots[PPU_INPUT_SLOT_COUNT];
} PpuSharedData;

#endif
