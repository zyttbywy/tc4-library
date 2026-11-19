#ifndef IPS200_PORT_H
#define IPS200_PORT_H

#include "Ifx_Types.h"
#include "Port/Std/IfxPort.h"

/* ST7789 wiring from the supplied board schematic. Change only this block
 * when the display is moved to another set of GPIOs. */
#define IPS200_SCLK_PORT       (&MODULE_P20)
#define IPS200_SCLK_PIN        (13U)
#define IPS200_MOSI_PORT       (&MODULE_P20)
#define IPS200_MOSI_PIN        (14U)
#define IPS200_RST_PORT        (&MODULE_P20)
#define IPS200_RST_PIN         (11U)
#define IPS200_DC_PORT         (&MODULE_P20)
#define IPS200_DC_PIN          (10U)
#define IPS200_CS_PORT         (&MODULE_P20)
#define IPS200_CS_PIN          (7U)
#define IPS200_BL_PORT         (&MODULE_P20)
#define IPS200_BL_PIN          (12U)

#define IPS200_QSPI_BAUDRATE_HZ (20000000U)

void ips200_port_init(void);
void ips200_port_delay_ms(uint32 milliseconds);
void ips200_port_cs_low(void);
void ips200_port_cs_high(void);
void ips200_port_command_mode(void);
void ips200_port_data_mode(void);
void ips200_port_write8(uint8 value);
boolean ips200_port_write(const uint8 *data, uint32 length);

#endif
