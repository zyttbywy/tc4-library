#include "scc8660_port.h"

#include "Port/Std/IfxPort.h"
#include "Stm/Std/IfxStm.h"

#define SCC8660_SCCB_DELAY_CYCLES (800U)

static void scc8660_sccb_delay(const Scc8660_Sccb *bus)
{
    uint32 delay = (uint32)bus->raw[10] |
                   ((uint32)bus->raw[11] << 8U) |
                   ((uint32)bus->raw[12] << 16U) |
                   ((uint32)bus->raw[13] << 24U);
    volatile uint32 i;

    for (i = 0U; i < delay; ++i)
    {
        __asm__ volatile ("nop");
    }
}

static void scc8660_scl_low(void)
{
    IfxPort_setPinLow(SCC8660_SCCB_SCL_PORT, SCC8660_SCCB_SCL_PIN);
}

static void scc8660_scl_high(void)
{
    IfxPort_setPinHigh(SCC8660_SCCB_SCL_PORT, SCC8660_SCCB_SCL_PIN);
}

static void scc8660_sda_low(void)
{
    IfxPort_setPinModeOutput(SCC8660_SCCB_SDA_PORT, SCC8660_SCCB_SDA_PIN,
                             IfxPort_OutputMode_openDrain,
                             IfxPort_OutputIdx_general);
    IfxPort_setPinLow(SCC8660_SCCB_SDA_PORT, SCC8660_SCCB_SDA_PIN);
}

static void scc8660_sda_release(void)
{
    IfxPort_setPinModeInput(SCC8660_SCCB_SDA_PORT, SCC8660_SCCB_SDA_PIN,
                            IfxPort_InputMode_noPullDevice);
}

static boolean scc8660_sda_read(void)
{
    return IfxPort_getPinState(SCC8660_SCCB_SDA_PORT,
                               SCC8660_SCCB_SDA_PIN);
}

static void scc8660_sccb_start(Scc8660_Sccb *bus)
{
    scc8660_sda_release();
    scc8660_scl_high();
    scc8660_sccb_delay(bus);
    scc8660_sda_low();
    scc8660_sccb_delay(bus);
    scc8660_scl_low();
    scc8660_sccb_delay(bus);
}

static void scc8660_sccb_stop(Scc8660_Sccb *bus)
{
    scc8660_scl_low();
    scc8660_sda_low();
    scc8660_sccb_delay(bus);
    scc8660_scl_high();
    scc8660_sccb_delay(bus);
    scc8660_sda_release();
    scc8660_sccb_delay(bus);
}

static boolean scc8660_sccb_write_byte(Scc8660_Sccb *bus, uint8 data)
{
    uint8 mask;

    for (mask = 0x80U; mask != 0U; mask >>= 1U)
    {
        scc8660_scl_low();
        if ((data & mask) != 0U)
        {
            scc8660_sda_release();
        }
        else
        {
            scc8660_sda_low();
        }
        scc8660_sccb_delay(bus);
        scc8660_scl_high();
        scc8660_sccb_delay(bus);
    }

    scc8660_scl_low();
    scc8660_sda_release();
    scc8660_sccb_delay(bus);
    scc8660_scl_high();
    scc8660_sccb_delay(bus);
    {
        boolean acknowledged = !scc8660_sda_read();
        scc8660_scl_low();
        scc8660_sccb_delay(bus);
        return acknowledged;
    }
}

static uint8 scc8660_sccb_read_byte(Scc8660_Sccb *bus, boolean nack)
{
    uint8 value = 0U;
    uint8 i;

    scc8660_sda_release();
    for (i = 0U; i < 8U; ++i)
    {
        scc8660_scl_low();
        scc8660_sccb_delay(bus);
        scc8660_scl_high();
        scc8660_sccb_delay(bus);
        value = (uint8)((value << 1U) |
                        (scc8660_sda_read() ? 1U : 0U));
    }

    scc8660_scl_low();
    if (nack)
    {
        scc8660_sda_release();
    }
    else
    {
        scc8660_sda_low();
    }
    scc8660_sccb_delay(bus);
    scc8660_scl_high();
    scc8660_sccb_delay(bus);
    scc8660_scl_low();
    scc8660_sda_release();
    return value;
}

void scc8660_port_sccb_init(Scc8660_Sccb *bus)
{
    uint8 i;

    for (i = 0U; i < sizeof(bus->raw); ++i)
    {
        bus->raw[i] = 0U;
    }

    bus->raw[0] = SCC8660_SCCB_SCL_PIN;
    bus->raw[4] = SCC8660_SCCB_SDA_PIN;
    bus->raw[10] = (uint8)SCC8660_SCCB_DELAY_CYCLES;
    bus->raw[11] = (uint8)(SCC8660_SCCB_DELAY_CYCLES >> 8U);

    IfxPort_setPinModeOutput(SCC8660_SCCB_SCL_PORT, SCC8660_SCCB_SCL_PIN,
                             IfxPort_OutputMode_pushPull,
                             IfxPort_OutputIdx_general);
    scc8660_scl_high();
    scc8660_sda_release();
}

void soft_iic_sccb_write_register(void *object, uint8 registerName, uint8 data)
{
    Scc8660_Sccb *bus = (Scc8660_Sccb *)object;
    uint8 address = bus->raw[8];

    scc8660_sccb_start(bus);
    (void)scc8660_sccb_write_byte(bus, (uint8)(address << 1U));
    (void)scc8660_sccb_write_byte(bus, registerName);
    (void)scc8660_sccb_write_byte(bus, data);
    scc8660_sccb_stop(bus);
}

uint8 soft_iic_sccb_read_register(void *object, uint8 registerName)
{
    Scc8660_Sccb *bus = (Scc8660_Sccb *)object;
    uint8 address = bus->raw[8];
    uint8 value;

    scc8660_sccb_start(bus);
    (void)scc8660_sccb_write_byte(bus, (uint8)(address << 1U));
    (void)scc8660_sccb_write_byte(bus, registerName);
    scc8660_sccb_stop(bus);

    scc8660_sccb_start(bus);
    (void)scc8660_sccb_write_byte(bus, (uint8)((address << 1U) | 1U));
    value = scc8660_sccb_read_byte(bus, TRUE);
    scc8660_sccb_stop(bus);
    return value;
}

void system_delay_ms(uint32 milliseconds)
{
    IfxStm_waitTicks(&MODULE_CPU0,
                     IfxStm_getTicksFromMilliseconds(milliseconds));
}
