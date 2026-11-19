#ifndef WIFI_SPI_PORT_H
#define WIFI_SPI_PORT_H

#include "Ifx_Types.h"

#define WIFI_SPI_CS_PORT   (&MODULE_P01)
#define WIFI_SPI_CS_PIN    (3U)
#define WIFI_SPI_INT_PORT  (&MODULE_P01)
#define WIFI_SPI_INT_PIN   (4U)
#define WIFI_SPI_RST_PORT  (&MODULE_P02)
#define WIFI_SPI_RST_PIN   (11U)

boolean wifi_spi_port_init(void);
void wifi_spi_port_reset(void);
boolean wifi_spi_port_is_ready(void);
boolean wifi_spi_port_wait_ready(uint32 timeoutMs);
boolean wifi_spi_port_write(const uint8 *data, uint32 length);
boolean wifi_spi_port_transfer(const uint8 *txData, uint8 *rxData,
                               uint32 length);
void wifi_spi_port_cs_low(void);
void wifi_spi_port_cs_high(void);

#endif
