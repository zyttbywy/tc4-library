#ifndef PPU_MODEL_CONFIG_H
#define PPU_MODEL_CONFIG_H
#define PPU_MODEL_SCORE_THRESHOLD (0.25F)

/* Shared model contract. Must match the ONNX graph, generated C and host input. */
#define PPU_TASK_CLASSIFICATION (1U)
#define PPU_TASK_DETECTION      (2U)
#define PPU_TASK_BENCHMARK      (3U)
#define PPU_MODEL_TASK PPU_TASK_CLASSIFICATION
#define PPU_MODEL_CONTRACT (0x4b1e57faU)
#define PPU_MODEL_DETECTION_ROWS (0U)

#define PPU_MODEL_INPUT_WIDTH (80U)
#define PPU_MODEL_INPUT_HEIGHT (80U)
#define PPU_MODEL_INPUT_CHANNELS (3U)
#define PPU_MODEL_OUTPUT_CHANNELS (10U)
#define PPU_CARD_CLASS_COUNT (10U)
#define PPU_MODEL_INPUT_PLANE_SIZE \
    (PPU_MODEL_INPUT_WIDTH * PPU_MODEL_INPUT_HEIGHT)
#define PPU_MODEL_INPUT_SIZE \
    (PPU_MODEL_INPUT_CHANNELS * PPU_MODEL_INPUT_PLANE_SIZE)

/* The camera input is RGB. The float adapter converts it to NCHW RGB/255. */
/* Class indices follow the model's output order. */
#if PPU_MODEL_TASK == PPU_TASK_CLASSIFICATION
#if (PPU_CARD_CLASS_COUNT < 2U) || \
    (PPU_CARD_CLASS_COUNT > PPU_MODEL_OUTPUT_CHANNELS)
#error "Invalid PPU classifier output contract"
#endif
#endif

#endif
