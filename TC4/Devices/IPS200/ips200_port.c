#include "ips200_port.h"
#include "Bsp.h"
#include "Cpu/Std/IfxCpu.h"
#include "Qspi/SpiMaster/IfxQspi_SpiMaster.h"
#include "Src/Std/IfxSrc.h"
#include "Stm/Std/IfxStm.h"
#include "_PinMap/IfxQspi_PinMap.h"

#define IPS200_QSPI_MODULE          (&MODULE_QSPI0)
#define IPS200_QSPI_TX_PRIORITY     (33U)
#define IPS200_QSPI_RX_PRIORITY     (34U)
#define IPS200_QSPI_ERROR_PRIORITY  (35U)
#define IPS200_QSPI_TIMEOUT_MS      (50U)
#define IPS200_QSPI_TRANSFER_CHUNK  (16384U)

static IfxQspi_SpiMaster g_ips200Spi;
static IfxQspi_SpiMaster_Channel g_ips200Channel;
static boolean g_ips200PortReady = FALSE;

static const IfxQspi_SpiMaster_Pins g_ips200Pins =
{
    &IfxQspi0_SCLK_F_P20_13_OUT,
    IfxPort_OutputMode_pushPull,
    &IfxQspi0_MTSR_F_P20_14_OUT,
    IfxPort_OutputMode_pushPull,
    NULL_PTR,
    IfxPort_InputMode_noPullDevice,
    IfxPort_PadDriver_cmosAutomotiveSpeed3,
    NULL_PTR
};

static void ips200_port_recover_transfer(void)
{
    boolean interruptsEnabled = IfxCpu_disableInterrupts();

    /* A timeout can leave both the QSPI state machine and the iLLD software
     * handle busy. Reset only the FIFO/state machine so pin and baud
     * configuration remain intact for the next LCD transaction. */
    IfxPort_setPinHigh(IPS200_CS_PORT, IPS200_CS_PIN);
    IfxQspi_requestReset(IPS200_QSPI_MODULE,
                         IfxQspi_Reset_stateMachineAndFifo);
    IfxQspi_clearAllEventFlags(IPS200_QSPI_MODULE);
    IfxSrc_clearRequest(IfxQspi_getTransmitSrc(IPS200_QSPI_MODULE));
    IfxSrc_clearRequest(IfxQspi_getReceiveSrc(IPS200_QSPI_MODULE));
    IfxSrc_clearRequest(IfxQspi_getErrorSrc(IPS200_QSPI_MODULE));
    g_ips200Channel.errorFlags.parityError = FALSE;
    g_ips200Channel.errorFlags.configurationError = FALSE;
    g_ips200Channel.errorFlags.baudrateError = FALSE;
    g_ips200Channel.errorFlags.txFifoOverflowError = FALSE;
    g_ips200Channel.errorFlags.txFifoUnderflowError = FALSE;
    g_ips200Channel.errorFlags.rxFifoOverflowError = FALSE;
    g_ips200Channel.errorFlags.rxFifoUnderflowError = FALSE;
    g_ips200Channel.errorFlags.expectTimeoutError = FALSE;
    g_ips200Channel.flags.onTransfer = 0U;
    g_ips200Channel.firstWrite = TRUE;
    g_ips200Channel.tx.data = NULL_PTR;
    g_ips200Channel.tx.remaining = 0U;
    g_ips200Channel.rx.data = NULL_PTR;
    g_ips200Channel.rx.remaining = 0U;
    g_ips200Spi.sending = 0U;
    Ifx__dsync();
    IfxCpu_restoreInterrupts(interruptsEnabled);
}

static boolean ips200_port_wait_transfer(void)
{
    uint64 timeout = IfxStm_get(BSP_DEFAULT_TIMER) +
                     IfxStm_getTicksFromMilliseconds(
                         IPS200_QSPI_TIMEOUT_MS);
    boolean serviceInPolling = IfxCpu_areInterruptsEnabled() == FALSE;

    while (IfxQspi_SpiMaster_getStatus(&g_ips200Channel) ==
           IfxQspi_Status_busy)
    {
        /* Display initialization runs before global interrupts are enabled. */
        if (serviceInPolling != FALSE)
        {
            if (IfxQspi_getErrorFlags(IPS200_QSPI_MODULE) != 0U)
            {
                IfxQspi_SpiMaster_isrError(&g_ips200Spi);
                ips200_port_recover_transfer();
                return FALSE;
            }
            if (IfxQspi_getReceiveFifoLevel(IPS200_QSPI_MODULE) != 0U)
            {
                IfxQspi_SpiMaster_isrReceive(&g_ips200Spi);
            }
            if (IfxQspi_getTransmitFifoLevel(IPS200_QSPI_MODULE) <
                IFXQSPI_HWFIFO_DEPTH)
            {
                IfxQspi_SpiMaster_isrTransmit(&g_ips200Spi);
            }
        }

        if ((sint64)(IfxStm_get(BSP_DEFAULT_TIMER) - timeout) >= 0)
        {
            ips200_port_recover_transfer();
            return FALSE;
        }
    }

    if (IfxQspi_SpiMaster_isError(&g_ips200Spi, IfxQspi_Error_parity) ||
        IfxQspi_SpiMaster_isError(&g_ips200Spi, IfxQspi_Error_configuration) ||
        IfxQspi_SpiMaster_isError(&g_ips200Spi, IfxQspi_Error_baudrate) ||
        IfxQspi_SpiMaster_isError(&g_ips200Spi, IfxQspi_Error_expectTimeout) ||
        IfxQspi_SpiMaster_isError(&g_ips200Spi, IfxQspi_Error_txfifoOverflow) ||
        IfxQspi_SpiMaster_isError(&g_ips200Spi, IfxQspi_Error_txfifoUnderflow) ||
        IfxQspi_SpiMaster_isError(&g_ips200Spi, IfxQspi_Error_rxfifoOverflow) ||
        IfxQspi_SpiMaster_isError(&g_ips200Spi, IfxQspi_Error_rxfifoUnderflow))
    {
        ips200_port_recover_transfer();
        return FALSE;
    }

    return TRUE;
}

IFX_INTERRUPT(Ips200_Qspi_Tx_ISR, 0, IPS200_QSPI_TX_PRIORITY)
{
    IfxQspi_SpiMaster_isrTransmit(&g_ips200Spi);
}

IFX_INTERRUPT(Ips200_Qspi_Rx_ISR, 0, IPS200_QSPI_RX_PRIORITY)
{
    IfxQspi_SpiMaster_isrReceive(&g_ips200Spi);
}

IFX_INTERRUPT(Ips200_Qspi_Error_ISR, 0, IPS200_QSPI_ERROR_PRIORITY)
{
    IfxQspi_SpiMaster_isrError(&g_ips200Spi);
}

void ips200_port_init(void)
{
    IfxQspi_SpiMaster_Config moduleConfig;
    IfxQspi_SpiMaster_ChannelConfig channelConfig;

    IfxPort_setPinModeOutput(IPS200_RST_PORT, IPS200_RST_PIN,
                             IfxPort_OutputMode_pushPull, IfxPort_OutputIdx_general);
    IfxPort_setPinModeOutput(IPS200_DC_PORT, IPS200_DC_PIN,
                             IfxPort_OutputMode_pushPull, IfxPort_OutputIdx_general);
    IfxPort_setPinModeOutput(IPS200_CS_PORT, IPS200_CS_PIN,
                             IfxPort_OutputMode_pushPull, IfxPort_OutputIdx_general);
    IfxPort_setPinModeOutput(IPS200_BL_PORT, IPS200_BL_PIN,
                             IfxPort_OutputMode_pushPull, IfxPort_OutputIdx_general);

    IfxPort_setPinHigh(IPS200_CS_PORT, IPS200_CS_PIN);
    IfxPort_setPinHigh(IPS200_DC_PORT, IPS200_DC_PIN);
    IfxPort_setPinHigh(IPS200_RST_PORT, IPS200_RST_PIN);
    IfxPort_setPinHigh(IPS200_BL_PORT, IPS200_BL_PIN);

    IfxQspi_SpiMaster_initModuleConfig(&moduleConfig, IPS200_QSPI_MODULE);
    moduleConfig.mode = IfxQspi_Mode_master;
    moduleConfig.maximumBaudrate = (float32)IPS200_QSPI_BAUDRATE_HZ;
    moduleConfig.txPriority = IPS200_QSPI_TX_PRIORITY;
    moduleConfig.rxPriority = IPS200_QSPI_RX_PRIORITY;
    moduleConfig.erPriority = IPS200_QSPI_ERROR_PRIORITY;
    moduleConfig.isrProvider = IfxSrc_Tos_cpu0;
    moduleConfig.pins = &g_ips200Pins;
    moduleConfig.dma.useDma = FALSE;
    moduleConfig.dma.dmaIndex = IfxDma_Index_0;
    IfxQspi_SpiMaster_initModule(&g_ips200Spi, &moduleConfig);

    IfxQspi_SpiMaster_initChannelConfig(&channelConfig, &g_ips200Spi);
    channelConfig.ch.channelId = IfxQspi_ChannelId_0;
    channelConfig.ch.baudrate = (float32)IPS200_QSPI_BAUDRATE_HZ;
    channelConfig.ch.mode.clockPolarity = IfxQspi_ClockPolarity_idleLow;
    channelConfig.ch.mode.shiftClock =
        IfxQspi_ShiftClock_shiftTransmitDataOnTrailingEdge;
    channelConfig.ch.mode.dataHeading = IfxQspi_DataHeading_msbFirst;
    channelConfig.ch.mode.dataWidth = 8U;
    channelConfig.sls.output.pin = NULL_PTR;
    channelConfig.mode = IfxQspi_SpiMaster_Mode_shortContinuous;
    IfxQspi_SpiMaster_initChannel(&g_ips200Channel, &channelConfig);

    g_ips200PortReady = TRUE;
}

void ips200_port_delay_ms(uint32 milliseconds)
{
    while (milliseconds-- != 0U)
    {
        /* Use STM ticks directly. The DAVE project does not call initTime(),
         * so Bsp.h's TimeConst_1ms is not guaranteed to be initialized. */
        IfxStm_waitTicks(BSP_DEFAULT_TIMER,
                         IfxStm_getTicksFromMilliseconds(1U));
    }
}

void ips200_port_cs_low(void) { IfxPort_setPinLow(IPS200_CS_PORT, IPS200_CS_PIN); }
void ips200_port_cs_high(void) { IfxPort_setPinHigh(IPS200_CS_PORT, IPS200_CS_PIN); }
void ips200_port_command_mode(void) { IfxPort_setPinLow(IPS200_DC_PORT, IPS200_DC_PIN); }
void ips200_port_data_mode(void) { IfxPort_setPinHigh(IPS200_DC_PORT, IPS200_DC_PIN); }

void ips200_port_write8(uint8 value)
{
    (void)ips200_port_write(&value, 1U);
}

boolean ips200_port_write(const uint8 *data, uint32 length)
{
    if ((g_ips200PortReady == FALSE) || (data == NULL_PTR) ||
        (length == 0U))
    {
        return FALSE;
    }

    while (length != 0U)
    {
        uint32 chunkLength = length > IPS200_QSPI_TRANSFER_CHUNK ?
            IPS200_QSPI_TRANSFER_CHUNK : length;
        IfxQspi_Status status = IfxQspi_SpiMaster_exchange(
            &g_ips200Channel, data, NULL_PTR, (Ifx_SizeT)chunkLength);

        if ((status != IfxQspi_Status_ok) ||
            (ips200_port_wait_transfer() == FALSE))
        {
            return FALSE;
        }
        data += chunkLength;
        length -= chunkLength;
    }
    return TRUE;
}
