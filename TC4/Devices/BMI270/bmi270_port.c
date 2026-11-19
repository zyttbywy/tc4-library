#include "bmi270_port.h"

#include <string.h>

#include "Cpu/Std/IfxCpu.h"
#include "Bsp.h"
#include "Port/Std/IfxPort.h"
#include "Stm/Std/IfxStm.h"
#include "Qspi/SpiMaster/IfxQspi_SpiMaster.h"
#include "_PinMap/IfxQspi_PinMap.h"

#define BMI270_QSPI_TX_PRIORITY (30U)
#define BMI270_QSPI_RX_PRIORITY (31U)
#define BMI270_QSPI_ER_PRIORITY (32U)
#define BMI270_TRANSFER_TIMEOUT_MS (100U)

static IfxQspi_SpiMaster g_bmi270Spi;
static IfxQspi_SpiMaster_Channel g_bmi270Channel;
static boolean g_bmi270PortReady = FALSE;

/* BMI270 SPI reads return one dummy byte after the register address. */
static uint8 g_bmi270ReadTx[258];
static uint8 g_bmi270ReadRx[258];
static uint8 g_bmi270WriteTx[8193];

static const IfxQspi_SpiMaster_Pins g_bmi270Pins =
{
    &IfxQspi2_SCLK_P15_3_OUT,
    IfxPort_OutputMode_pushPull,
    &IfxQspi2_MTSR_P15_5_OUT,
    IfxPort_OutputMode_pushPull,
    &IfxQspi2_MRSTE_P15_2_IN,
    IfxPort_InputMode_noPullDevice,
    IfxPort_PadDriver_cmosAutomotiveSpeed3,
    NULL_PTR
};

static void bmi270_cs_low(void)
{
    IfxPort_setPinLow(BMI270_CS_PORT, BMI270_CS_PIN);
}

static void bmi270_cs_high(void)
{
    IfxPort_setPinHigh(BMI270_CS_PORT, BMI270_CS_PIN);
}

static boolean bmi270_wait_transfer(void)
{
    uint64 timeout = IfxStm_get(BSP_DEFAULT_TIMER) +
                     IfxStm_getTicksFromMilliseconds(BMI270_TRANSFER_TIMEOUT_MS);
    boolean serviceInPolling = (IfxCpu_areInterruptsEnabled() == FALSE);

    while (IfxQspi_SpiMaster_getStatus(&g_bmi270Channel) == IfxQspi_Status_busy)
    {
        /* The normal path is serviced by QSPI TX/RX interrupts. This fallback
         * keeps initialization usable when the caller has not enabled global
         * interrupts yet. */
        if (serviceInPolling != FALSE)
        {
            if (IfxQspi_getReceiveFifoLevel(BMI270_SPI_MODULE) != 0U)
            {
                IfxQspi_SpiMaster_isrReceive(&g_bmi270Spi);
            }
            if (IfxQspi_getTransmitFifoLevel(BMI270_SPI_MODULE) < 16U)
            {
                IfxQspi_SpiMaster_isrTransmit(&g_bmi270Spi);
            }
        }

        if ((sint64)(IfxStm_get(BSP_DEFAULT_TIMER) - timeout) >= 0)
        {
            return FALSE;
        }
    }

    return !IfxQspi_SpiMaster_isError(&g_bmi270Spi, IfxQspi_Error_expectTimeout) &&
           !IfxQspi_SpiMaster_isError(&g_bmi270Spi, IfxQspi_Error_configuration) &&
           !IfxQspi_SpiMaster_isError(&g_bmi270Spi, IfxQspi_Error_baudrate);
}

IFX_INTERRUPT(Bmi270_Qspi_Tx_ISR, 0, BMI270_QSPI_TX_PRIORITY)
{
    IfxQspi_SpiMaster_isrTransmit(&g_bmi270Spi);
}

IFX_INTERRUPT(Bmi270_Qspi_Rx_ISR, 0, BMI270_QSPI_RX_PRIORITY)
{
    IfxQspi_SpiMaster_isrReceive(&g_bmi270Spi);
}

IFX_INTERRUPT(Bmi270_Qspi_Er_ISR, 0, BMI270_QSPI_ER_PRIORITY)
{
    IfxQspi_SpiMaster_isrError(&g_bmi270Spi);
}

boolean bmi270_port_init(void)
{
    IfxQspi_SpiMaster_Config moduleConfig;
    IfxQspi_SpiMaster_ChannelConfig channelConfig;

    IfxPort_setPinModeOutput(BMI270_CS_PORT, BMI270_CS_PIN,
                             IfxPort_OutputMode_pushPull,
                             IfxPort_OutputIdx_general);
    bmi270_cs_high();

    IfxQspi_SpiMaster_initModuleConfig(&moduleConfig, BMI270_SPI_MODULE);
    moduleConfig.mode = IfxQspi_Mode_master;
    moduleConfig.maximumBaudrate = (float32)BMI270_SPI_HZ;
    moduleConfig.txPriority = BMI270_QSPI_TX_PRIORITY;
    moduleConfig.rxPriority = BMI270_QSPI_RX_PRIORITY;
    moduleConfig.erPriority = BMI270_QSPI_ER_PRIORITY;
    moduleConfig.isrProvider = IfxSrc_Tos_cpu0;
    moduleConfig.pins = &g_bmi270Pins;
    moduleConfig.dma.useDma = FALSE;
    moduleConfig.dma.dmaIndex = IfxDma_Index_0;
    IfxQspi_SpiMaster_initModule(&g_bmi270Spi, &moduleConfig);

    IfxQspi_SpiMaster_initChannelConfig(&channelConfig, &g_bmi270Spi);
    channelConfig.ch.baudrate = (float32)BMI270_SPI_HZ;
    channelConfig.ch.mode.clockPolarity = IfxQspi_ClockPolarity_idleLow;
    /* BMI270 uses SPI mode 0: idle-low clock, sample on the leading
     * (rising) edge and change data on the trailing edge. */
    channelConfig.ch.mode.shiftClock = IfxQspi_ShiftClock_shiftTransmitDataOnTrailingEdge;
    channelConfig.ch.mode.dataHeading = IfxQspi_DataHeading_msbFirst;
    channelConfig.ch.mode.dataWidth = 8U;
    channelConfig.sls.output.pin = NULL_PTR;
    channelConfig.mode = IfxQspi_SpiMaster_Mode_shortContinuous;
    IfxQspi_SpiMaster_initChannel(&g_bmi270Channel, &channelConfig);

    g_bmi270PortReady = TRUE;
    return TRUE;
}

boolean bmi270_port_write(uint8 reg, const uint8 *data, uint32 length)
{
    IfxQspi_Status status;

    if ((g_bmi270PortReady == FALSE) || (data == NULL_PTR) ||
        (length > 8192U))
    {
        return FALSE;
    }

    g_bmi270WriteTx[0] = (uint8)(reg & 0x7FU);
    (void)memcpy(&g_bmi270WriteTx[1], data, length);

    bmi270_cs_low();
    status = IfxQspi_SpiMaster_exchange(&g_bmi270Channel,
                                        g_bmi270WriteTx,
                                        NULL_PTR,
                                        (Ifx_SizeT)(length + 1U));
    if (status == IfxQspi_Status_ok)
    {
        if (bmi270_wait_transfer() == FALSE)
        {
            bmi270_cs_high();
            return FALSE;
        }
    }
    bmi270_cs_high();
    return status == IfxQspi_Status_ok;
}

boolean bmi270_port_read(uint8 reg, uint8 *data, uint32 length)
{
    IfxQspi_Status status;
    uint32 i;

    if ((g_bmi270PortReady == FALSE) || (data == NULL_PTR) ||
        (length == 0U) || (length > 256U))
    {
        return FALSE;
    }

    g_bmi270ReadTx[0] = (uint8)(reg | 0x80U);
    for (i = 1U; i < (length + 2U); ++i)
    {
        g_bmi270ReadTx[i] = 0U;
    }

    bmi270_cs_low();
    status = IfxQspi_SpiMaster_exchange(&g_bmi270Channel,
                                        g_bmi270ReadTx,
                                        g_bmi270ReadRx,
                                        (Ifx_SizeT)(length + 2U));
    if (status == IfxQspi_Status_ok)
    {
        if (bmi270_wait_transfer() == FALSE)
        {
            bmi270_cs_high();
            return FALSE;
        }
    }
    bmi270_cs_high();

    if (status != IfxQspi_Status_ok)
    {
        return FALSE;
    }

    (void)memcpy(data, &g_bmi270ReadRx[2], length);
    return TRUE;
}

void bmi270_port_delay_us(uint32 microseconds)
{
    IfxStm_waitTicks(BSP_DEFAULT_TIMER,
                     IfxStm_getTicksFromMicroseconds(microseconds));
}

void bmi270_port_delay_ms(uint32 milliseconds)
{
    while (milliseconds-- != 0U)
    {
        bmi270_port_delay_us(1000U);
    }
}
