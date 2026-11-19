#include "wifi_spi_port.h"
#include "wifi_spi_config.h"

#if WIFI_SPI_APP_ENABLE

#include "Bsp.h"
#include "Cpu/Std/IfxCpu.h"
#include "Port/Std/IfxPort.h"
#include "Qspi/SpiMaster/IfxQspi_SpiMaster.h"
#include "Stm/Std/IfxStm.h"
#include "_PinMap/IfxQspi_PinMap.h"

#define WIFI_SPI_QSPI_MODULE      (&MODULE_QSPI3)
#define WIFI_SPI_TX_PRIORITY      (36U)
#define WIFI_SPI_RX_PRIORITY      (37U)
#define WIFI_SPI_ERROR_PRIORITY   (38U)

static IfxQspi_SpiMaster g_wifiSpi;
static IfxQspi_SpiMaster_Channel g_wifiSpiChannel;
static boolean g_wifiSpiReady = FALSE;

static const IfxQspi_SpiMaster_Pins g_wifiSpiPins =
{
    &IfxQspi3_SCLK_P01_7_OUT,
    IfxPort_OutputMode_pushPull,
    &IfxQspi3_MTSR_P01_6_OUT,
    IfxPort_OutputMode_pushPull,
    &IfxQspi3_MRSTC_P01_5_IN,
    IfxPort_InputMode_noPullDevice,
    IfxPort_PadDriver_cmosAutomotiveSpeed3,
    NULL_PTR
};

static boolean wifi_spi_port_wait_exchange(void)
{
    uint64 timeout = IfxStm_get(BSP_DEFAULT_TIMER) +
                     IfxStm_getTicksFromMilliseconds(100U);
    boolean polling = IfxCpu_areInterruptsEnabled() == FALSE;

    while (IfxQspi_SpiMaster_getStatus(&g_wifiSpiChannel) ==
           IfxQspi_Status_busy)
    {
        if (polling != FALSE)
        {
            if (IfxQspi_getReceiveFifoLevel(WIFI_SPI_QSPI_MODULE) != 0U)
            {
                IfxQspi_SpiMaster_isrReceive(&g_wifiSpi);
            }
            if (IfxQspi_getTransmitFifoLevel(WIFI_SPI_QSPI_MODULE) < 16U)
            {
                IfxQspi_SpiMaster_isrTransmit(&g_wifiSpi);
            }
        }
        if ((sint64)(IfxStm_get(BSP_DEFAULT_TIMER) - timeout) >= 0)
        {
            return FALSE;
        }
    }

    return !IfxQspi_SpiMaster_isError(&g_wifiSpi,
                                       IfxQspi_Error_expectTimeout) &&
           !IfxQspi_SpiMaster_isError(&g_wifiSpi,
                                       IfxQspi_Error_configuration) &&
           !IfxQspi_SpiMaster_isError(&g_wifiSpi,
                                       IfxQspi_Error_baudrate);
}

IFX_INTERRUPT(WifiSpi_Qspi_Tx_ISR, 0, WIFI_SPI_TX_PRIORITY)
{
    IfxQspi_SpiMaster_isrTransmit(&g_wifiSpi);
}

IFX_INTERRUPT(WifiSpi_Qspi_Rx_ISR, 0, WIFI_SPI_RX_PRIORITY)
{
    IfxQspi_SpiMaster_isrReceive(&g_wifiSpi);
}

IFX_INTERRUPT(WifiSpi_Qspi_Error_ISR, 0, WIFI_SPI_ERROR_PRIORITY)
{
    IfxQspi_SpiMaster_isrError(&g_wifiSpi);
}

boolean wifi_spi_port_init(void)
{
    IfxQspi_SpiMaster_Config moduleConfig;
    IfxQspi_SpiMaster_ChannelConfig channelConfig;

    IfxPort_setPinModeOutput(WIFI_SPI_CS_PORT, WIFI_SPI_CS_PIN,
                             IfxPort_OutputMode_pushPull,
                             IfxPort_OutputIdx_general);
    IfxPort_setPinModeOutput(WIFI_SPI_RST_PORT, WIFI_SPI_RST_PIN,
                             IfxPort_OutputMode_pushPull,
                             IfxPort_OutputIdx_general);
    IfxPort_setPinModeInput(WIFI_SPI_INT_PORT, WIFI_SPI_INT_PIN,
                            IfxPort_InputMode_pullDown);
    IfxPort_setPinHigh(WIFI_SPI_CS_PORT, WIFI_SPI_CS_PIN);
    IfxPort_setPinHigh(WIFI_SPI_RST_PORT, WIFI_SPI_RST_PIN);

    IfxQspi_SpiMaster_initModuleConfig(&moduleConfig, WIFI_SPI_QSPI_MODULE);
    moduleConfig.mode = IfxQspi_Mode_master;
    moduleConfig.maximumBaudrate = (float32)WIFI_SPI_BAUDRATE_HZ;
    moduleConfig.txPriority = WIFI_SPI_TX_PRIORITY;
    moduleConfig.rxPriority = WIFI_SPI_RX_PRIORITY;
    moduleConfig.erPriority = WIFI_SPI_ERROR_PRIORITY;
    moduleConfig.isrProvider = IfxSrc_Tos_cpu0;
    moduleConfig.pins = &g_wifiSpiPins;
    moduleConfig.dma.useDma = FALSE;
    moduleConfig.dma.dmaIndex = IfxDma_Index_0;
    IfxQspi_SpiMaster_initModule(&g_wifiSpi, &moduleConfig);

    IfxQspi_SpiMaster_initChannelConfig(&channelConfig, &g_wifiSpi);
    channelConfig.ch.baudrate = (float32)WIFI_SPI_BAUDRATE_HZ;
    channelConfig.ch.mode.clockPolarity = IfxQspi_ClockPolarity_idleLow;
    channelConfig.ch.mode.shiftClock =
        IfxQspi_ShiftClock_shiftTransmitDataOnTrailingEdge;
    channelConfig.ch.mode.dataHeading = IfxQspi_DataHeading_msbFirst;
    channelConfig.ch.mode.dataWidth = 8U;
    channelConfig.ch.mode.csActiveLevel = Ifx_ActiveState_low;
    channelConfig.ch.mode.csInactiveDelay = IfxQspi_SlsoTiming_1;
    channelConfig.ch.mode.csLeadDelay = IfxQspi_SlsoTiming_1;
    channelConfig.ch.mode.csTrailDelay = IfxQspi_SlsoTiming_1;
    channelConfig.sls.output.pin = NULL_PTR;
    channelConfig.mode = IfxQspi_SpiMaster_Mode_shortContinuous;
    IfxQspi_SpiMaster_initChannel(&g_wifiSpiChannel, &channelConfig);

    /* Match the reference driver's transfer-complete boundary for the
     * software-controlled CS transactions used by the WiFi module. */
    IfxQspi_configPT1Event(WIFI_SPI_QSPI_MODULE,
                           IfxQspi_PhaseTransitionEvent_endOfFrame);

    g_wifiSpiReady = TRUE;
    return TRUE;
}

void wifi_spi_port_reset(void)
{
    IfxPort_setPinLow(WIFI_SPI_RST_PORT, WIFI_SPI_RST_PIN);
    IfxStm_waitTicks(BSP_DEFAULT_TIMER,
                     IfxStm_getTicksFromMilliseconds(10U));
    IfxPort_setPinHigh(WIFI_SPI_RST_PORT, WIFI_SPI_RST_PIN);
    IfxStm_waitTicks(BSP_DEFAULT_TIMER,
                     IfxStm_getTicksFromMilliseconds(100U));
}

boolean wifi_spi_port_wait_ready(uint32 timeoutMs)
{
    uint64 timeout = IfxStm_get(BSP_DEFAULT_TIMER) +
                     IfxStm_getTicksFromMilliseconds(timeoutMs);

    while (wifi_spi_port_is_ready() == FALSE)
    {
        if ((sint64)(IfxStm_get(BSP_DEFAULT_TIMER) - timeout) >= 0)
        {
            return FALSE;
        }
    }
    return TRUE;
}

boolean wifi_spi_port_is_ready(void)
{
    return IfxPort_getPinState(WIFI_SPI_INT_PORT, WIFI_SPI_INT_PIN) != FALSE;
}

boolean wifi_spi_port_write(const uint8 *data, uint32 length)
{
    IfxQspi_Status status;

    if ((g_wifiSpiReady == FALSE) || (data == NULL_PTR) || (length == 0U))
    {
        return FALSE;
    }
    status = IfxQspi_SpiMaster_exchange(&g_wifiSpiChannel, data, NULL_PTR,
                                        (Ifx_SizeT)length);
    return (status == IfxQspi_Status_ok) && wifi_spi_port_wait_exchange();
}

boolean wifi_spi_port_transfer(const uint8 *txData, uint8 *rxData,
                               uint32 length)
{
    IfxQspi_Status status;

    if ((g_wifiSpiReady == FALSE) || (txData == NULL_PTR) ||
        (rxData == NULL_PTR) || (length == 0U))
    {
        return FALSE;
    }
    status = IfxQspi_SpiMaster_exchange(&g_wifiSpiChannel, txData, rxData,
                                        (Ifx_SizeT)length);
    return (status == IfxQspi_Status_ok) && wifi_spi_port_wait_exchange();
}

void wifi_spi_port_cs_low(void)
{
    IfxPort_setPinLow(WIFI_SPI_CS_PORT, WIFI_SPI_CS_PIN);
}

void wifi_spi_port_cs_high(void)
{
    IfxPort_setPinHigh(WIFI_SPI_CS_PORT, WIFI_SPI_CS_PIN);
}

#endif
