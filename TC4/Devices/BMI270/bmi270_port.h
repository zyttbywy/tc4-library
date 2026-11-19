#ifndef BMI270_PORT_H
#define BMI270_PORT_H

#include "Ifx_Types.h"

/* TC4Dx BGA292, QSPI2 pin assignment. CS is software-controlled so a long
 * configuration upload can be split into several QSPI transfers while the
 * BMI270 still sees one continuous chip-select window. */
#define BMI270_SCLK_PORT   (&MODULE_P15)
#define BMI270_SCLK_PIN    (3U)
#define BMI270_MOSI_PORT   (&MODULE_P15)
#define BMI270_MOSI_PIN    (5U)
#define BMI270_MISO_PORT   (&MODULE_P15)
#define BMI270_MISO_PIN    (2U)
#define BMI270_CS_PORT     (&MODULE_P15)
#define BMI270_CS_PIN      (0U)

#define BMI270_SPI_MODULE  (&MODULE_QSPI2)
/* Start at a conservative rate for jumper-wire testing. Once the ID is
 * stable, this can be raised to 10000000U on a short, well-grounded trace. */
#define BMI270_SPI_HZ      (1000000U)

boolean bmi270_port_init(void);
boolean bmi270_port_write(uint8 reg, const uint8 *data, uint32 length);
boolean bmi270_port_read(uint8 reg, uint8 *data, uint32 length);
void bmi270_port_delay_us(uint32 microseconds);
void bmi270_port_delay_ms(uint32 milliseconds);

#endif
