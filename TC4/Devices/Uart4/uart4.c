#include "uart4.h"

#include "Asclin/Asc/IfxAsclin_Asc.h"
#include "Cpu/Irq/IfxCpu_Irq.h"
#include "_PinMap/IfxAsclin_PinMap.h"

#define UART4_TX_ISR_PRIORITY (40U)
#define UART4_RX_ISR_PRIORITY (41U)
#define UART4_ER_ISR_PRIORITY (42U)
#define UART4_TX_BUFFER_SIZE   (256U)
#define UART4_RX_BUFFER_SIZE   (256U)

static IfxAsclin_Asc g_uart4;
IFX_ALIGN(8) static uint8 g_uart4TxBuffer[
    UART4_TX_BUFFER_SIZE + sizeof(Ifx_Fifo) + 8U];
IFX_ALIGN(8) static uint8 g_uart4RxBuffer[
    UART4_RX_BUFFER_SIZE + sizeof(Ifx_Fifo) + 8U];
static volatile boolean g_uart4Ready = FALSE;
static volatile uint32 g_uart4OverflowCount = 0U;

static const IfxAsclin_Asc_Pins g_uart4Pins =
{
    NULL_PTR,
    IfxPort_InputMode_pullUp,
    &IfxAsclin4_RXA_P00_12_IN,
    IfxPort_InputMode_pullUp,
    NULL_PTR,
    IfxPort_OutputMode_pushPull,
    &IfxAsclin4_TX_P00_9_OUT,
    IfxPort_OutputMode_pushPull,
    IfxPort_PadDriver_cmosAutomotiveSpeed1
};

IFX_INTERRUPT(Uart4_Tx_ISR, 0, UART4_TX_ISR_PRIORITY)
{
    IfxAsclin_Asc_isrTransmit(&g_uart4);
}

IFX_INTERRUPT(Uart4_Rx_ISR, 0, UART4_RX_ISR_PRIORITY)
{
    IfxAsclin_Asc_isrReceive(&g_uart4);
    if (g_uart4.rxSwFifoOverflow != FALSE)
    {
        ++g_uart4OverflowCount;
        g_uart4.rxSwFifoOverflow = FALSE;
    }
}

IFX_INTERRUPT(Uart4_Error_ISR, 0, UART4_ER_ISR_PRIORITY)
{
    IfxAsclin_Asc_isrError(&g_uart4);
}

boolean uart4_init(uint32 baudrate)
{
    IfxAsclin_Asc_Config config;
    IfxAsclin_Status status;

    if (baudrate == 0U)
    {
        return FALSE;
    }

    g_uart4Ready = FALSE;
    g_uart4OverflowCount = 0U;

    IfxAsclin_Asc_initModuleConfig(&config, &MODULE_ASCLIN4);
    config.baudrate.prescaler = 1U;
    config.baudrate.baudrate = baudrate;
    config.interrupt.txPriority = UART4_TX_ISR_PRIORITY;
    config.interrupt.rxPriority = UART4_RX_ISR_PRIORITY;
    config.interrupt.erPriority = UART4_ER_ISR_PRIORITY;
    config.interrupt.typeOfService = IfxSrc_Tos_cpu0;
    config.interrupt.vmId = IfxSrc_VmId_0;
    config.txBuffer = &g_uart4TxBuffer[0];
    config.txBufferSize = UART4_TX_BUFFER_SIZE;
    config.rxBuffer = &g_uart4RxBuffer[0];
    config.rxBufferSize = UART4_RX_BUFFER_SIZE;
    config.pins = &g_uart4Pins;

    status = IfxAsclin_Asc_initModule(&g_uart4, &config);
    g_uart4Ready = status == IfxAsclin_Status_noError;
    return g_uart4Ready;
}

boolean uart4_is_ready(void)
{
    return g_uart4Ready;
}

uint32 uart4_available(void)
{
    sint32 count;

    if (g_uart4Ready == FALSE)
    {
        return 0U;
    }
    count = IfxAsclin_Asc_getReadCount(&g_uart4);
    return (count > 0) ? (uint32)count : 0U;
}

boolean uart4_try_read_byte(uint8 *value)
{
    return uart4_read(value, 1U) == 1U;
}

uint32 uart4_read(uint8 *buffer, uint32 capacity)
{
    uint32 available;
    Ifx_SizeT count;

    if ((g_uart4Ready == FALSE) || (buffer == NULL_PTR) ||
        (capacity == 0U))
    {
        return 0U;
    }

    available = uart4_available();
    if (available > capacity)
    {
        available = capacity;
    }
    if (available == 0U)
    {
        return 0U;
    }

    count = (Ifx_SizeT)available;
    (void)IfxAsclin_Asc_read(&g_uart4, buffer, &count, TIME_NULL);
    return (uint32)count;
}

boolean uart4_write(const uint8 *data, uint32 length)
{
    Ifx_SizeT count;
    boolean result;

    if ((g_uart4Ready == FALSE) || (data == NULL_PTR))
    {
        return FALSE;
    }
    if (length == 0U)
    {
        return TRUE;
    }

    count = (Ifx_SizeT)length;
    result = IfxAsclin_Asc_write(&g_uart4, data, &count, TIME_INFINITE);
    return (result != FALSE) && ((uint32)count == length);
}

boolean uart4_write_string(const char *text)
{
    uint32 length = 0U;

    if (text == NULL_PTR)
    {
        return FALSE;
    }
    while (text[length] != '\0')
    {
        ++length;
    }
    return uart4_write((const uint8 *)text, length);
}

uint32 uart4_get_overflow_count(void)
{
    return g_uart4OverflowCount;
}
