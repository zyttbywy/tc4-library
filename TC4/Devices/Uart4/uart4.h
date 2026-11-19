#ifndef UART4_H
#define UART4_H

#include "Ifx_Types.h"

#define UART4_DEFAULT_BAUDRATE (115200U)

boolean uart4_init(uint32 baudrate);
boolean uart4_is_ready(void);
uint32 uart4_available(void);
boolean uart4_try_read_byte(uint8 *value);
uint32 uart4_read(uint8 *buffer, uint32 capacity);
boolean uart4_write(const uint8 *data, uint32 length);
boolean uart4_write_string(const char *text);
uint32 uart4_get_overflow_count(void);

#endif
