#include "Devices/Ppu/ppu_interface.h"

#include "IfxApApu.h"
#include "IfxPpucCore.h"
#include "IfxPpucStu.h"
#include "IfxSrc.h"

#define PPU_BOOT_WAIT_LIMIT    (50000000U)
typedef struct
{
    uint32 vectorSourceAddress;
    uint32 vectorDestinationAddress;
    uint32 vectorSize;
    uint32 sharedDataAddress;
} PpuImageInfo;

static uint32 g_ppuSubmitSequence;
static uint32 g_ppuLastResultSequence;

extern uint32 __PPU_IF_CONSTANTS[];
extern uint32 __PPU_CODE_START[];
extern uint32 __PPU_CODE_END[];
extern uint64 __PPU_CSM_START[];
extern uint64 __PPU_CSM_END[];
extern uint64 __PPU_VCCM_START[];
extern uint64 __PPU_VCCM_END[];
extern uint64 __PPU_LMURAM_START[];
extern uint64 __PPU_LMURAM_END[];

static void ppu_interface_clear_memory(uint64 *start, uint64 *end)
{
    volatile uint64 *address = (volatile uint64 *)start;

    while (address < (volatile uint64 *)end)
    {
        *address++ = 0ULL;
    }
}

static boolean ppu_interface_image_info_valid(const PpuImageInfo *info)
{
    uint32 sourceEnd;
    uint32 destinationEnd;

    if ((info == NULL_PTR) || (info->vectorSize == 0U))
    {
        return FALSE;
    }

    sourceEnd = info->vectorSourceAddress + info->vectorSize;
    destinationEnd = info->vectorDestinationAddress + info->vectorSize;

    return (info->vectorSourceAddress >= (uint32)__PPU_CODE_START) &&
           (sourceEnd > info->vectorSourceAddress) &&
           (sourceEnd <= (uint32)__PPU_CODE_END) &&
           (info->vectorDestinationAddress >= (uint32)__PPU_CSM_START) &&
           (destinationEnd > info->vectorDestinationAddress) &&
           (destinationEnd <= (uint32)__PPU_CSM_END);
}

static volatile PpuSharedData *ppu_interface_shared_data(void)
{
    const PpuImageInfo *imageInfo =
        (const PpuImageInfo *)__PPU_IF_CONSTANTS;
    uint32 statusEnd = imageInfo->sharedDataAddress +
                       (uint32)sizeof(PpuSharedData);

    if ((imageInfo->sharedDataAddress < (uint32)__PPU_LMURAM_START) ||
        (statusEnd < imageInfo->sharedDataAddress) ||
        (statusEnd > (uint32)__PPU_LMURAM_END))
    {
        return NULL_PTR;
    }

    return (volatile PpuSharedData *)imageInfo->sharedDataAddress;
}

static void ppu_interface_configure_access(void)
{
    IfxApApu_ApuConfig accessConfig;
    IfxApApu_ApuMemoryConfig memoryConfig;

    IfxApApu_initConfig(&accessConfig);
    memoryConfig.apuConfig = &accessConfig;
    memoryConfig.rgnlaVal = 0U;
    memoryConfig.rgnuaVal = 0U;

    IfxApApu_configureAccessToLmus(&memoryConfig);
    IfxPpucCore_configureAccessToPpuc(&accessConfig);
    IfxPpucCore_configureAccessToPpucCsm(&accessConfig);
    IfxPpucCore_configureAccessToPpucVccm(&accessConfig);
    IfxPpucStu_configureAccessToPpucStuDmi(&accessConfig);
}

boolean ppu_interface_start(void)
{
    const PpuImageInfo *imageInfo =
        (const PpuImageInfo *)__PPU_IF_CONSTANTS;
    const uint32 *source;
    volatile uint32 *destination;
    uint32 wordCount;
    uint32 waitCount;

    g_ppuSubmitSequence = 0U;
    g_ppuLastResultSequence = 0U;

    if ((ppu_interface_image_info_valid(imageInfo) == FALSE) ||
        (ppu_interface_shared_data() == NULL_PTR)) return FALSE;

    ppu_interface_configure_access();
    IfxPpucCore_enableModule(&MODULE_PPU);

    for (waitCount = 0U; IfxPpucCore_isModuleEnabled(&MODULE_PPU) != TRUE; ++waitCount)
        if (waitCount == PPU_BOOT_WAIT_LIMIT) return FALSE;

    ppu_interface_clear_memory(__PPU_CSM_START, __PPU_CSM_END);
    ppu_interface_clear_memory(__PPU_VCCM_START, __PPU_VCCM_END);
    ppu_interface_clear_memory(__PPU_LMURAM_START, __PPU_LMURAM_END);


    source = (const uint32 *)imageInfo->vectorSourceAddress;
    destination = (volatile uint32 *)imageInfo->vectorDestinationAddress;
    wordCount = (imageInfo->vectorSize + sizeof(uint32) - 1U) /
                sizeof(uint32);

    while (wordCount > 0U)
    {
        *destination++ = *source++;
        wordCount--;
    }

    IfxSrc_init(&MODULE_SRC.PPU.ICI, IfxSrc_Tos_ppu,
                (Ifx_Priority)0, (IfxSrc_VmId)0);
    IfxPpucCore_startCore(&MODULE_PPU);

    for (waitCount = 0U; waitCount < PPU_BOOT_WAIT_LIMIT; waitCount++)
    {
        if (IfxSrc_isRequested(&MODULE_SRC.GPSR[0].SR0) != FALSE)
        {
            IfxSrc_clearRequest(&MODULE_SRC.GPSR[0].SR0);
            return ppu_interface_model_ready();
        }
    }

    return FALSE;
}

uint32 ppu_interface_heartbeat(void)
{
    volatile PpuSharedData *benchmark = ppu_interface_shared_data();

    return benchmark == NULL_PTR ? 0U : benchmark->heartbeat;
}

boolean ppu_interface_benchmark_read(PpuBenchmarkStatus *status)
{
    volatile PpuSharedData *benchmark = ppu_interface_shared_data();

    if ((status == NULL_PTR) || (benchmark == NULL_PTR) ||
        (benchmark->magic != PPU_SHARED_MAGIC))
    {
        return FALSE;
    }

    status->heartbeat = benchmark->heartbeat;
    status->magic = benchmark->magic;
    status->runCount = benchmark->runCount;
    status->lastCycles = benchmark->lastCycles;
    status->minCycles = benchmark->minCycles;
    status->maxCycles = benchmark->maxCycles;
    status->inferenceMs = benchmark->inferenceMs;
    status->fps = benchmark->fps;
    status->outputChecksum = benchmark->outputChecksum;
    status->submittedFrames = benchmark->submittedFrames;
    status->droppedFrames = benchmark->droppedFrames;
    status->resultGeneration = benchmark->resultGeneration;
    status->resultSequence = benchmark->resultSequence;
    status->resultCount = benchmark->resultCount;
    status->activeSlot = benchmark->activeSlot;
    return TRUE;
}

boolean ppu_interface_model_ready(void)
{
    volatile PpuSharedData *shared = ppu_interface_shared_data();
    return (shared != NULL_PTR) && (shared->magic == PPU_SHARED_MAGIC) &&
           (shared->modelContract == PPU_MODEL_CONTRACT);
}

static uint8 ppu_input_byte(uint8 pixel)
{
#if defined(PPU_MODEL_INPUT_LUT)
    static const uint8 table[256] = PPU_MODEL_INPUT_LUT;
    return table[pixel];
#else
    return pixel;
#endif
}

static boolean ppu_submit_rgb565(const uint16 *image, uint16 width, uint16 height,
                                 uint16 stride, boolean swapBytes, boolean resize,
                                 uint32 *sequence)
{
    volatile PpuSharedData *shared = ppu_interface_shared_data();
    volatile PpuInputSlot *slot = NULL_PTR;
    uint16 cropX;
    uint16 cropY;
    uint16 x;
    uint16 y;
    uint32 slotIndex;
    uint32 pixelIndex = 0U;

    if ((shared == NULL_PTR) || (shared->magic != PPU_SHARED_MAGIC) ||
        (shared->modelContract != PPU_MODEL_CONTRACT) ||
        (image == NULL_PTR) || (width == 0U) || (height == 0U) ||
        (stride < width) || (!resize && ((width < PPU_MODEL_INPUT_WIDTH) ||
                                        (height < PPU_MODEL_INPUT_HEIGHT))))
    {
        return FALSE;
    }

    for (slotIndex = 0U; slotIndex < PPU_INPUT_SLOT_COUNT; slotIndex++)
    {
        if (shared->slots[slotIndex].state == PPU_SLOT_EMPTY)
        {
            slot = &shared->slots[slotIndex];
            break;
        }
    }

    if (slot == NULL_PTR)
    {
        shared->droppedFrames++;
        return FALSE;
    }

    cropX = resize ? 0U : (uint16)((width - PPU_MODEL_INPUT_WIDTH) / 2U);
    cropY = resize ? 0U : (uint16)((height - PPU_MODEL_INPUT_HEIGHT) / 2U);

    for (y = 0U; y < PPU_MODEL_INPUT_HEIGHT; y++)
    {
        uint32 sourceY = resize ? (uint32)y * height / PPU_MODEL_INPUT_HEIGHT : cropY + y;
        const uint16 *sourceRow = &image[sourceY * stride + cropX];

        for (x = 0U; x < PPU_MODEL_INPUT_WIDTH; x++)
        {
            uint32 sourceX = resize ? (uint32)x * width / PPU_MODEL_INPUT_WIDTH : x;
            uint16 rawPixel = sourceRow[sourceX];
            uint16 pixel = swapBytes ? (uint16)((rawPixel >> 8U) | (rawPixel << 8U)) : rawPixel;
            uint8 red5 = (uint8)((pixel >> 11U) & 0x1FU);
            uint8 green6 = (uint8)((pixel >> 5U) & 0x3FU);
            uint8 blue5 = (uint8)(pixel & 0x1FU);

            slot->input[pixelIndex] =
                ppu_input_byte((uint8)((red5 << 3U) | (red5 >> 2U)));
            slot->input[PPU_MODEL_INPUT_PLANE_SIZE + pixelIndex] =
                ppu_input_byte((uint8)((green6 << 2U) | (green6 >> 4U)));
            slot->input[(2U * PPU_MODEL_INPUT_PLANE_SIZE) + pixelIndex] =
                ppu_input_byte((uint8)((blue5 << 3U) | (blue5 >> 2U)));
            pixelIndex++;
        }
    }

    g_ppuSubmitSequence++;
    if (g_ppuSubmitSequence == 0U)
    {
        g_ppuSubmitSequence = 1U;
    }
    if (sequence != NULL_PTR) *sequence = g_ppuSubmitSequence;
    slot->sequence = g_ppuSubmitSequence;
    Ifx__mem_barrier;
    slot->state = PPU_SLOT_READY;
    shared->submittedFrames++;
    Ifx__mem_barrier;
    return TRUE;
}

boolean ppu_interface_submit_rgb565(const uint16 *image, uint16 width, uint16 height)
{
    return ppu_submit_rgb565(image, width, height, width, TRUE, FALSE, NULL_PTR);
}

boolean ppu_interface_submit_image(const uint16 *image, uint16 width, uint16 height,
                                   uint16 stride, boolean swapBytes, uint32 *sequence)
{
    return ppu_submit_rgb565(image, width, height, stride, swapBytes, TRUE, sequence);
}

boolean ppu_interface_submit_binary_mask(const uint8 *mask,
                                         uint16 width,
                                         uint16 height)
{
    volatile PpuSharedData *shared = ppu_interface_shared_data();
    volatile PpuInputSlot *slot = NULL_PTR;
    uint16 stride;
    uint16 x;
    uint16 y;
    uint32 slotIndex;
    uint32 pixelIndex = 0U;

    if ((shared == NULL_PTR) || (shared->magic != PPU_SHARED_MAGIC) ||
        (shared->modelContract != PPU_MODEL_CONTRACT) ||
        (mask == NULL_PTR) || (width != PPU_MODEL_INPUT_WIDTH) ||
        (height != PPU_MODEL_INPUT_HEIGHT))
    {
        return FALSE;
    }

    for (slotIndex = 0U; slotIndex < PPU_INPUT_SLOT_COUNT; slotIndex++)
    {
        if (shared->slots[slotIndex].state == PPU_SLOT_EMPTY)
        {
            slot = &shared->slots[slotIndex];
            break;
        }
    }
    if (slot == NULL_PTR)
    {
        shared->droppedFrames++;
        return FALSE;
    }

    stride = (uint16)((width + 7U) / 8U);
    for (y = 0U; y < height; y++)
    {
        for (x = 0U; x < width; x++)
        {
            uint32 bitIndex = (uint32)y * stride * 8U + x;
            uint8 value = (mask[bitIndex >> 3U] &
                           (uint8)(1U << (7U - (bitIndex & 7U)))) != 0U ?
                          255U : 0U;

            value = ppu_input_byte(value);
            slot->input[pixelIndex] = value;
            slot->input[PPU_MODEL_INPUT_PLANE_SIZE + pixelIndex] = value;
            slot->input[(2U * PPU_MODEL_INPUT_PLANE_SIZE) + pixelIndex] =
                value;
            pixelIndex++;
        }
    }

    g_ppuSubmitSequence++;
    if (g_ppuSubmitSequence == 0U)
    {
        g_ppuSubmitSequence = 1U;
    }
    slot->sequence = g_ppuSubmitSequence;
    Ifx__mem_barrier;
    slot->state = PPU_SLOT_READY;
    shared->submittedFrames++;
    Ifx__mem_barrier;
    return TRUE;
}

boolean ppu_interface_result_read(PpuInferenceResult *result)
{
    volatile PpuSharedData *shared = ppu_interface_shared_data();
    uint32 attempt;

    if ((result == NULL_PTR) || (shared == NULL_PTR) ||
        (shared->magic != PPU_SHARED_MAGIC) ||
        (shared->modelContract != PPU_MODEL_CONTRACT))
    {
        return FALSE;
    }

    for (attempt = 0U; attempt < 2U; attempt++)
    {
        uint32 generationBefore = shared->resultGeneration;
        uint32 sequence;
        uint32 count;
        uint32 index;

        if ((generationBefore & 1U) != 0U)
        {
            continue;
        }

        Ifx__mem_barrier;
        sequence = shared->resultSequence;
        if ((sequence == 0U) || (sequence == g_ppuLastResultSequence))
        {
            return FALSE;
        }

        count = shared->resultCount;
        if (count > PPU_MAX_DETECTIONS)
        {
            count = PPU_MAX_DETECTIONS;
        }

        result->sequence = sequence;
        result->count = (uint8)count;
        for (index = 0U; index < count; index++)
        {
            result->boxes[index] = shared->boxes[index];
        }

        Ifx__mem_barrier;
        if ((generationBefore == shared->resultGeneration) &&
            (sequence == shared->resultSequence))
        {
            g_ppuLastResultSequence = sequence;
            return TRUE;
        }
    }

    return FALSE;
}

boolean ppu_interface_classification_read(PpuClassificationResult *result)
{
    volatile PpuSharedData *shared = ppu_interface_shared_data();
    uint32 attempt;

    if ((result == NULL_PTR) || (shared == NULL_PTR) ||
        (shared->magic != PPU_SHARED_MAGIC) ||
        (shared->modelContract != PPU_MODEL_CONTRACT))
    {
        return FALSE;
    }

    for (attempt = 0U; attempt < 2U; attempt++)
    {
        uint32 generationBefore = shared->resultGeneration;
        uint32 sequence;
        uint32 classIndex;
        uint32 scoreQ15;
        uint32 resultCount;
        float32 margin;

        if ((generationBefore & 1U) != 0U)
        {
            continue;
        }

        Ifx__mem_barrier;
        sequence = shared->resultSequence;
        if ((sequence == 0U) || (sequence == g_ppuLastResultSequence))
        {
            return FALSE;
        }
        classIndex = shared->resultClass;
        scoreQ15 = shared->resultScoreQ15;
        margin = shared->resultMargin;
        resultCount = shared->resultCount;

        Ifx__mem_barrier;
        if ((generationBefore == shared->resultGeneration) &&
            (sequence == shared->resultSequence))
        {
            if ((resultCount != 1U) || (classIndex >= PPU_CARD_CLASS_COUNT))
            {
                g_ppuLastResultSequence = sequence;
                return FALSE;
            }
            if (scoreQ15 > 32767U)
            {
                scoreQ15 = 32767U;
            }
            result->sequence = sequence;
            result->classIndex = classIndex < 256U ? (uint8)classIndex : 255U;
            result->scoreQ15 = (uint16)scoreQ15;
            result->confidence = (uint8)((scoreQ15 * 100U + 16383U) /
                                         32767U);
            result->margin = margin;
            g_ppuLastResultSequence = sequence;
            return TRUE;
        }
    }

    return FALSE;
}

boolean ppu_interface_read_model_result(uint32 sequence, PpuInferenceResult *detections,
                                       PpuClassificationResult *classification)
{
    volatile PpuSharedData *shared = ppu_interface_shared_data();
    uint32 generation, count, index, score;
    if (!ppu_interface_model_ready() || sequence == 0U ||
        detections == NULL_PTR || classification == NULL_PTR) return FALSE;
    generation = shared->resultGeneration;
    if (generation & 1U) return FALSE;
    Ifx__mem_barrier;
    if (shared->resultSequence != sequence) return FALSE;
    count = shared->resultCount;
    detections->sequence = sequence;
    detections->count = 0U;
    classification->sequence = sequence;
    classification->classIndex = 255U;
    classification->scoreQ15 = 0U;
    classification->confidence = 0U;
    classification->margin = 0.0F;
    if ((PPU_MODEL_TASK == PPU_TASK_CLASSIFICATION) && count == 1U &&
        shared->resultClass < PPU_CARD_CLASS_COUNT)
    {
        score = shared->resultScoreQ15;
        if (score > 32767U) score = 32767U;
        classification->classIndex = (uint8)shared->resultClass;
        classification->scoreQ15 = (uint16)score;
        classification->confidence = (uint8)((score * 100U + 16383U) / 32767U);
        classification->margin = shared->resultMargin;
    }
    else if (PPU_MODEL_TASK == PPU_TASK_DETECTION && count <= PPU_MAX_DETECTIONS)
    {
        detections->count = (uint8)count;
        for (index = 0U; index < count; ++index) detections->boxes[index] = shared->boxes[index];
    }
    Ifx__mem_barrier;
    return generation == shared->resultGeneration;
}
