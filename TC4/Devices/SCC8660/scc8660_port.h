#ifndef SCC8660_PORT_H
#define SCC8660_PORT_H

#include "Ifx_Types.h"

#define SCC8660_DATA_PORT     (&MODULE_P00)
#define SCC8660_DATA_PIN_BASE (0U)
#define SCC8660_PCLK_PORT     (&MODULE_P02)
#define SCC8660_PCLK_PIN      (1U)
#define SCC8660_VSYNC_PORT    (&MODULE_P02)
#define SCC8660_VSYNC_PIN     (0U)
#define SCC8660_SCCB_SCL_PORT (&MODULE_P02)
#define SCC8660_SCCB_SCL_PIN  (3U)
#define SCC8660_SCCB_SDA_PORT (&MODULE_P02)
#define SCC8660_SCCB_SDA_PIN  (2U)

/* The Seekfree configuration object copies this 24-byte object by fixed
 * offsets. Keep it opaque so its TC264 ABI does not leak into TC4 code. */
typedef struct
{
    uint8 raw[24];
} Scc8660_Sccb;

void scc8660_port_sccb_init(Scc8660_Sccb *bus);
void soft_iic_sccb_write_register(void *bus, uint8 registerName, uint8 data);
uint8 soft_iic_sccb_read_register(void *bus, uint8 registerName);
void system_delay_ms(uint32 milliseconds);

#endif
