#ifndef STM32_UART1_H
#define STM32_UART1_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void uart1_init(uint32_t baudrate);
void uart1_write_byte(uint8_t byte);
void uart1_write(const uint8_t *data, size_t len);
void uart1_flush_tx(void);
bool uart1_read_byte(uint8_t *out_byte);

#endif /* STM32_UART1_H */
