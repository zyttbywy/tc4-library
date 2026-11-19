/*
 * SCC8660 TC4 DVP capture port.
 * The sensor configuration routine linked with this file is the unmodified
 * Seekfree zf_device_config.a object distributed with its GPLv3 TC264 library.
 */
#include "scc8660.h"
#include "scc8660_port.h"

#include "Cpu/Std/IfxCpu.h"
#include "Dma/Dma/IfxDma_Dma.h"
#include "Port/Std/IfxPort.h"
#include "Scu/Std/IfxScuEru.h"
#include "Src/Std/IfxSrc.h"
#include "Stm/Std/IfxStm.h"
#include "_PinMap/IfxScu_PinMap.h"

#define SCC8660_DMA_CHANNEL         (IfxDma_ChannelId_5)
#define SCC8660_DMA_SEGMENTS        (3U)
#define SCC8660_DMA_SEGMENT_BYTES   (SCC8660_IMAGE_BYTES / SCC8660_DMA_SEGMENTS)
#define SCC8660_VSYNC_ISR_PRIORITY  (69U)
#define SCC8660_DMA_ISR_PRIORITY    (70U)
#define SCC8660_INVALID_BUFFER      (0xFFU)

#if ((SCC8660_IMAGE_BYTES % SCC8660_DMA_SEGMENTS) != 0U)
#error "SCC8660_IMAGE_BYTES must be divisible by SCC8660_DMA_SEGMENTS"
#endif

#if (SCC8660_DMA_SEGMENT_BYTES > 0x3FFFU)
#error "SCC8660 DMA segment exceeds the TC4 transfer-count limit"
#endif

typedef enum
{
    SCC8660_CMD_INIT = 0,
    SCC8660_CMD_AUTO_EXP,
    SCC8660_CMD_BRIGHT,
    SCC8660_CMD_FPS,
    SCC8660_CMD_SET_COL,
    SCC8660_CMD_SET_ROW,
    SCC8660_CMD_PCLK_DIV,
    SCC8660_CMD_PCLK_MODE,
    SCC8660_CMD_COLOR_MODE,
    SCC8660_CMD_DATA_FORMAT,
    SCC8660_CMD_MANUAL_WB,
    SCC8660_CMD_COUNT
} Scc8660_Command;

extern uint8 scc8660_set_config_sccb(void *bus,
                                      sint16 config[SCC8660_CMD_COUNT][2]);
extern uint8 scc8660_set_brightness_sccb(uint16 brightness);
extern uint8 scc8660_set_manual_wb_sccb(uint16 whiteBalance);
extern uint8 scc8660_set_reg_sccb(uint8 address, uint16 data);

volatile uint8 scc8660_finish_flag = 0U;
volatile uint32 scc8660_poll_falling_count = 0U;
volatile uint32 scc8660_poll_rising_count = 0U;
volatile uint32 scc8660_capture_count = 0U;
volatile uint32 scc8660_dma_irq_count = 0U;
volatile uint32 scc8660_pclk_irq_count = 0U;
IFX_ALIGN(64) static uint16 g_scc8660FrameBuffers[
    SCC8660_FRAME_BUFFER_COUNT][SCC8660_HEIGHT][SCC8660_WIDTH];
uint16 (*scc8660_image)[SCC8660_WIDTH] = g_scc8660FrameBuffers[0];

static IfxDma_Dma g_scc8660Dma;
static IfxDma_Dma_Channel g_scc8660DmaChannel;
IFX_ALIGN(256) static Ifx_DMA_CH g_scc8660DmaList[SCC8660_DMA_SEGMENTS];

static volatile boolean g_scc8660Capturing = FALSE;
static volatile boolean g_scc8660DmaNeedsReinit = TRUE;
static volatile uint8 g_scc8660DmaSegment = 0U;
static volatile uint32 g_scc8660LostFrames = 0U;
static volatile uint8 g_scc8660CaptureBuffer = SCC8660_INVALID_BUFFER;
static volatile uint8 g_scc8660ReadyBuffer = SCC8660_INVALID_BUFFER;
static volatile uint8 g_scc8660ProcessingBuffer = SCC8660_INVALID_BUFFER;
static volatile boolean g_scc8660Ready = FALSE;

static sint16 g_scc8660Config[SCC8660_CMD_COUNT][2] =
{
    {SCC8660_CMD_INIT,        0},
    {SCC8660_CMD_AUTO_EXP,    SCC8660_AUTO_EXPOSURE},
    {SCC8660_CMD_BRIGHT,      SCC8660_BRIGHTNESS},
    {SCC8660_CMD_FPS,         SCC8660_FPS},
    {SCC8660_CMD_SET_COL,     SCC8660_WIDTH * 4},
    {SCC8660_CMD_SET_ROW,     SCC8660_HEIGHT},
    {SCC8660_CMD_PCLK_DIV,    SCC8660_PCLK_DIV},
    {SCC8660_CMD_PCLK_MODE,   SCC8660_PCLK_MODE},
    {SCC8660_CMD_COLOR_MODE,  SCC8660_COLOR_MODE},
    {SCC8660_CMD_DATA_FORMAT, SCC8660_DATA_FORMAT},
    {SCC8660_CMD_MANUAL_WB,   SCC8660_MANUAL_WB}
};

static void scc8660_configure_dma(uint8 bufferIndex)
{
    IfxDma_Dma_ChannelConfig config;
    uint8 i;
    uint8 *image = (uint8 *)&g_scc8660FrameBuffers[bufferIndex][0][0];

    /* On TC4 the channel SFRs cannot be touched until initChannel() assigns
     * the channel to a hardware resource partition through HRR. */
    if (g_scc8660DmaChannel.dma != NULL_PTR)
    {
        IfxDma_resetChannel(&MODULE_DMA0, SCC8660_DMA_CHANNEL);
    }
    IfxDma_Dma_initChannelConfig(&config, &g_scc8660Dma);
    config.channelId = SCC8660_DMA_CHANNEL;
    config.sourceAddress = (uint32)&SCC8660_DATA_PORT->IN.U;
    config.sourceAddressCircularRange = IfxDma_ChannelIncrementCircular_none;
    /* Keep the peripheral source address fixed.  On AURIX DMA this is the
     * documented fixed-source idiom: increment step 1 plus circular mode with
     * range NONE makes every move read the same SFR address. */
    config.sourceAddressIncrementStep = IfxDma_ChannelIncrementStep_1;
    config.sourceAddressIncrementDirection = IfxDma_ChannelIncrementDirection_positive;
    config.sourceCircularBufferEnabled = TRUE;
    config.destinationAddressIncrementStep = IfxDma_ChannelIncrementStep_1;
    config.destinationAddressIncrementDirection = IfxDma_ChannelIncrementDirection_positive;
    config.destinationAddressCircularRange = IfxDma_ChannelIncrementCircular_none;
    config.destinationCircularBufferEnabled = FALSE;
    config.transferCount = (uint16)SCC8660_DMA_SEGMENT_BYTES;
    config.blockMode = IfxDma_ChannelMove_1;
    /* One PCLK edge transfers exactly one byte from the camera bus. */
    config.requestMode = IfxDma_ChannelRequestMode_oneTransferPerRequest;
    config.operationMode = IfxDma_ChannelOperationMode_continuous;
    config.requestSource = IfxDma_ChannelRequestSource_peripheral;
    config.moveSize = IfxDma_ChannelMoveSize_8bit;
    config.busPriority = IfxDma_ChannelBusPriority_high;
    /* Match the TC377/TC387 Seekfree driver: initialize the channel disarmed.
     * It is enabled only on the VSYNC frame boundary.  Arming it here lets
     * blanking PCLK consume the transaction before a valid frame starts. */
    config.hardwareRequestEnabled = FALSE;
    config.channelInterruptEnabled = TRUE;
    config.transactionRequestLostInterruptEnabled = TRUE;
    config.channelInterruptPriority = SCC8660_DMA_ISR_PRIORITY;
    config.channelInterruptTypeOfService = IfxSrc_Tos_cpu0;
    config.channelVmId = IfxSrc_VmId_0;
    config.shadowControl = IfxDma_ChannelShadow_linkedList;

    for (i = 0U; i < SCC8660_DMA_SEGMENTS; ++i)
    {
        config.destinationAddress = IFXCPU_GLB_ADDR_DSPR(
            IfxCpu_getCoreId(), image + ((uint32)i * SCC8660_DMA_SEGMENT_BYTES));
        config.shadowAddress = IFXCPU_GLB_ADDR_DSPR(
            IfxCpu_getCoreId(),
            &g_scc8660DmaList[(i + 1U) % SCC8660_DMA_SEGMENTS]);

        if (i == 0U)
        {
            IfxDma_Dma_initChannel(&g_scc8660DmaChannel, &config);
        }
        IfxDma_Dma_initLinkedListEntry((void *)&g_scc8660DmaList[i],
                                        &config);
    }

    /* Make descriptor writes visible before the DMA engine is armed. */
    Ifx__mem_barrier;

    IfxDma_Dma_clearChannelInterrupt(&g_scc8660DmaChannel);
    IfxDma_clearChannelTransactionRequestLost(&MODULE_DMA0,
                                               SCC8660_DMA_CHANNEL);
    g_scc8660DmaNeedsReinit = FALSE;
}

static void scc8660_prepare_dma_buffer(uint8 bufferIndex)
{
    uint8 i;
    uint8 *image = (uint8 *)&g_scc8660FrameBuffers[bufferIndex][0][0];
    uint32 firstDestination = IFXCPU_GLB_ADDR_DSPR(
        IfxCpu_getCoreId(), image);

    /* The channel is disarmed between frames.  Only the destination words
     * and the live first transaction need changing; all timing and source
     * settings remain resident in the DMA channel. */
    for (i = 0U; i < SCC8660_DMA_SEGMENTS; ++i)
    {
        g_scc8660DmaList[i].DADR.U = IFXCPU_GLB_ADDR_DSPR(
            IfxCpu_getCoreId(), image + ((uint32)i * SCC8660_DMA_SEGMENT_BYTES));
    }
    IfxDma_Dma_setChannelDestinationAddress(&g_scc8660DmaChannel,
                                            firstDestination);
    g_scc8660DmaChannel.channel->SHADR.U = IFXCPU_GLB_ADDR_DSPR(
        IfxCpu_getCoreId(), &g_scc8660DmaList[1U]);
    g_scc8660DmaChannel.channel->CHCFGR.B.TREL =
        (uint16)SCC8660_DMA_SEGMENT_BYTES;
    Ifx__mem_barrier;
}

static void scc8660_configure_eru(IfxScu_Req_In *pin,
                                  boolean risingEdge,
                                  IfxScuEru_OutputChannel outputChannel,
                                  IfxSrc_Tos service,
                                  Ifx_Priority priority)
{
    IfxScuEru_InputChannel inputChannel =
        (IfxScuEru_InputChannel)pin->channelId;

    IfxScuEru_clearInputChannelConfiguration(inputChannel);
    IfxScuEru_clearOutputChannelConfiguration(outputChannel);
    IfxScuEru_initReqPin(pin, IfxPort_InputMode_noPullDevice);

    if (risingEdge)
    {
        IfxScuEru_disableFallingEdgeDetection(inputChannel);
        IfxScuEru_enableRisingEdgeDetection(inputChannel);
    }
    else
    {
        IfxScuEru_disableRisingEdgeDetection(inputChannel);
        IfxScuEru_enableFallingEdgeDetection(inputChannel);
    }

    IfxScuEru_connectTrigger(inputChannel,
        (IfxScuEru_InputNodePointer)outputChannel);
    IfxScuEru_enableExternalInput(inputChannel);
    /* TC4 splits the TC3xx trigger-pulse control into EIEN and TPEN.  TPEN
     * produces one request pulse per selected edge; LDEN auto-clear would
     * create a second pattern transition on the opposite PCLK edge. */
    IfxScuEru_disableAutoClear(inputChannel);
    IfxScuEru_enableExternalInputGeneration(inputChannel, TRUE);
    IfxScuEru_setFlagPatternDetection(outputChannel, inputChannel, TRUE);
    IfxScuEru_enablePatternDetectionTrigger(outputChannel);
    IfxScuEru_setInterruptGatingPattern(
        outputChannel, IfxScuEru_InterruptGatingPattern_alwaysActive);
    IfxScuEru_clearEventFlag(inputChannel);

    IfxSrc_init(&MODULE_SRC.SCUERU[outputChannel],
                service, priority, IfxSrc_VmId_0);
    IfxSrc_enable(&MODULE_SRC.SCUERU[outputChannel]);
}

static void scc8660_start_capture(void)
{
    uint8 bufferIndex;

    if (g_scc8660Capturing)
    {
        return;
    }

    for (bufferIndex = 0U;
         bufferIndex < SCC8660_FRAME_BUFFER_COUNT;
         ++bufferIndex)
    {
        if ((bufferIndex != g_scc8660ProcessingBuffer) &&
            ((g_scc8660Ready == FALSE) ||
             (bufferIndex != g_scc8660ReadyBuffer)))
        {
            break;
        }
    }
    if (bufferIndex >= SCC8660_FRAME_BUFFER_COUNT)
    {
        ++g_scc8660LostFrames;
        return;
    }

    if (g_scc8660DmaNeedsReinit != FALSE)
    {
        scc8660_configure_dma(bufferIndex);
    }
    else
    {
        scc8660_prepare_dma_buffer(bufferIndex);
    }

    /* Discard any PCLK/DMA status left over while the previous frame was
     * being displayed.  Otherwise the first segment ISR reports a stale
     * transaction-request-lost condition and the frame is discarded. */
    IfxScuEru_clearEventFlag(IfxScuEru_InputChannel_2);
    IfxDma_Dma_clearChannelInterrupt(&g_scc8660DmaChannel);
    IfxDma_clearChannelTransactionRequestLost(&MODULE_DMA0,
                                               SCC8660_DMA_CHANNEL);
    IfxSrc_clearRequest(&MODULE_SRC.SCUERU[IfxScuEru_OutputChannel_2]);
    IfxSrc_clearRequest(IfxDma_Dma_getSrcPointer(&g_scc8660DmaChannel));
    Ifx__dsync();

    /* Keep this assignment last. A stale DMA request that arrives while the
     * descriptors and status flags are being prepared must be ignored by the
     * ISR instead of being counted as the first segment of this frame. */
    g_scc8660CaptureBuffer = bufferIndex;
    g_scc8660DmaSegment = 0U;
    g_scc8660Capturing = TRUE;
    ++scc8660_capture_count;
    IfxDma_enableChannelTransaction(&MODULE_DMA0, SCC8660_DMA_CHANNEL);
}

IFX_INTERRUPT(SCC8660_Vsync_ISR, 0, SCC8660_VSYNC_ISR_PRIORITY)
{
    IfxSrc_clearRequest(&MODULE_SRC.SCUERU[IfxScuEru_OutputChannel_3]);
    IfxScuEru_clearEventFlag(IfxScuEru_InputChannel_3);
    ++scc8660_poll_rising_count;
    scc8660_start_capture();
}

IFX_INTERRUPT(SCC8660_Dma_ISR, 0, SCC8660_DMA_ISR_PRIORITY)
{
    ++scc8660_dma_irq_count;
    IfxDma_Dma_clearChannelInterrupt(&g_scc8660DmaChannel);

    /* A delayed request from the previous frame must not publish a fake
     * completion after the channel has already been disarmed. */
    if (g_scc8660Capturing == FALSE)
    {
        IfxDma_clearChannelTransactionRequestLost(&MODULE_DMA0,
                                                   SCC8660_DMA_CHANNEL);
        return;
    }

    if (IfxDma_getChannelTransactionRequestLost(&MODULE_DMA0,
                                                 SCC8660_DMA_CHANNEL))
    {
        IfxDma_disableChannelTransaction(&MODULE_DMA0, SCC8660_DMA_CHANNEL);
        IfxDma_clearChannelTransactionRequestLost(&MODULE_DMA0,
                                                   SCC8660_DMA_CHANNEL);
        g_scc8660Capturing = FALSE;
        g_scc8660DmaNeedsReinit = TRUE;
        ++g_scc8660LostFrames;
        return;
    }

    ++g_scc8660DmaSegment;
    if (g_scc8660DmaSegment >= SCC8660_DMA_SEGMENTS)
    {
        IfxDma_disableChannelTransaction(&MODULE_DMA0, SCC8660_DMA_CHANNEL);
        g_scc8660Capturing = FALSE;
        /* Publish only after the final DMA write is visible to the CPU. */
        Ifx__dsync();
        if (g_scc8660Ready != FALSE)
        {
            /* Keep the newest completed frame when the foreground has not
             * consumed the previous one yet, but account for the dropped
             * ready frame in diagnostics. */
            ++g_scc8660LostFrames;
        }
        g_scc8660ReadyBuffer = g_scc8660CaptureBuffer;
        g_scc8660Ready = TRUE;
        scc8660_finish_flag = 1U;
    }
}

uint8 scc8660_init(void)
{
    IfxDma_Dma_Config dmaConfig;
    Scc8660_Sccb sccb;
    uint8 pin;

    scc8660_finish_flag = 0U;
    g_scc8660Capturing = FALSE;
    g_scc8660DmaNeedsReinit = TRUE;
    g_scc8660CaptureBuffer = SCC8660_INVALID_BUFFER;
    g_scc8660ReadyBuffer = SCC8660_INVALID_BUFFER;
    g_scc8660ProcessingBuffer = SCC8660_INVALID_BUFFER;
    g_scc8660Ready = FALSE;
    scc8660_image = g_scc8660FrameBuffers[0];
    g_scc8660LostFrames = 0U;
    scc8660_poll_falling_count = 0U;
    scc8660_poll_rising_count = 0U;
    scc8660_capture_count = 0U;
    scc8660_dma_irq_count = 0U;
    scc8660_pclk_irq_count = 0U;

    IfxPort_setPinModeOutput(SCC8660_VSYNC_PORT, SCC8660_VSYNC_PIN,
                             IfxPort_OutputMode_pushPull,
                             IfxPort_OutputIdx_general);
    IfxPort_setPinModeOutput(SCC8660_PCLK_PORT, SCC8660_PCLK_PIN,
                             IfxPort_OutputMode_pushPull,
                             IfxPort_OutputIdx_general);
    IfxPort_setPinHigh(SCC8660_VSYNC_PORT, SCC8660_VSYNC_PIN);
    IfxPort_setPinHigh(SCC8660_PCLK_PORT, SCC8660_PCLK_PIN);
    system_delay_ms(200U);

    scc8660_port_sccb_init(&sccb);
    if (scc8660_set_config_sccb(&sccb, g_scc8660Config) != 0U)
    {
        return 1U;
    }

    for (pin = 0U; pin < 8U; ++pin)
    {
        IfxPort_setPinModeInput(SCC8660_DATA_PORT,
                                (uint8)(SCC8660_DATA_PIN_BASE + pin),
                                IfxPort_InputMode_noPullDevice);
    }

    IfxPort_setPinModeInput(SCC8660_VSYNC_PORT, SCC8660_VSYNC_PIN,
                            IfxPort_InputMode_noPullDevice);

    IfxDma_Dma_initModuleConfig(&dmaConfig, &MODULE_DMA0);
    IfxDma_Dma_initModule(&g_scc8660Dma, &dmaConfig);
    scc8660_configure_dma(0U);

    /* Route every rising PCLK edge from ERU input 2 to DMA0 channel 5. */
    scc8660_configure_eru(&IfxScu_REQ2B_P02_1_IN, TRUE,
                          IfxScuEru_OutputChannel_2,
                          IfxSrc_Tos_dma0,
                          (Ifx_Priority)SCC8660_DMA_CHANNEL);

    /* The SCC8660 frame starts at the falling VSYNC edge. This matches the
     * Seekfree TC4 reference driver; PCLK data capture remains rising-edge. */
    scc8660_configure_eru(&IfxScu_REQ3C_P02_0_IN, FALSE,
                          IfxScuEru_OutputChannel_3,
                          IfxSrc_Tos_cpu0,
                          SCC8660_VSYNC_ISR_PRIORITY);

    /* Camera clocks can already be toggling while global CPU interrupts are
     * disabled during application initialization. Start from a clean edge. */
    IfxScuEru_clearEventFlag(IfxScuEru_InputChannel_2);
    IfxScuEru_clearEventFlag(IfxScuEru_InputChannel_3);
    IfxDma_Dma_clearChannelInterrupt(&g_scc8660DmaChannel);
    IfxDma_clearChannelTransactionRequestLost(&MODULE_DMA0,
                                               SCC8660_DMA_CHANNEL);
    IfxSrc_clearRequest(&MODULE_SRC.SCUERU[IfxScuEru_OutputChannel_2]);
    IfxSrc_clearRequest(&MODULE_SRC.SCUERU[IfxScuEru_OutputChannel_3]);
    IfxSrc_clearRequest(IfxDma_Dma_getSrcPointer(&g_scc8660DmaChannel));
    Ifx__mem_barrier;
    return 0U;
}

void scc8660_poll(void)
{
    /* Kept for source compatibility. VSYNC is handled by the ERU ISR. */
}

boolean scc8660_is_frame_ready(void)
{
    return g_scc8660Ready;
}

uint16 (*scc8660_acquire_frame(void))[SCC8660_WIDTH]
{
    boolean interruptsEnabled;
    uint8 bufferIndex;

    interruptsEnabled = IfxCpu_disableInterrupts();
    if ((g_scc8660Ready == FALSE) ||
        (g_scc8660ReadyBuffer >= SCC8660_FRAME_BUFFER_COUNT))
    {
        IfxCpu_restoreInterrupts(interruptsEnabled);
        return NULL_PTR;
    }

    bufferIndex = g_scc8660ReadyBuffer;
    g_scc8660Ready = FALSE;
    g_scc8660ReadyBuffer = SCC8660_INVALID_BUFFER;
    g_scc8660ProcessingBuffer = bufferIndex;
    scc8660_image = g_scc8660FrameBuffers[bufferIndex];
    scc8660_finish_flag = 0U;
    IfxCpu_restoreInterrupts(interruptsEnabled);
    Ifx__mem_barrier;
    return scc8660_image;
}

void scc8660_release_frame(void)
{
    boolean interruptsEnabled = IfxCpu_disableInterrupts();

    Ifx__mem_barrier;
    g_scc8660ProcessingBuffer = SCC8660_INVALID_BUFFER;
    /* Preserve the legacy flag if a newer ready frame arrived while the
     * foreground was processing the released buffer. */
    scc8660_finish_flag = g_scc8660Ready != FALSE ? 1U : 0U;
    IfxCpu_restoreInterrupts(interruptsEnabled);
}

uint32 scc8660_get_lost_frame_count(void)
{
    return g_scc8660LostFrames;
}

uint32 scc8660_get_dma_remaining(void)
{
    return IfxDma_getChannelTransferCount(&MODULE_DMA0, SCC8660_DMA_CHANNEL);
}

uint8 scc8660_set_brightness(uint16 brightness)
{
    return scc8660_set_brightness_sccb(brightness);
}

uint8 scc8660_set_white_balance(uint16 whiteBalance)
{
    return scc8660_set_manual_wb_sccb(whiteBalance);
}

uint8 scc8660_set_reg(uint8 address, uint16 data)
{
    return scc8660_set_reg_sccb(address, data);
}
