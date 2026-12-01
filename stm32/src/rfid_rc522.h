#ifndef STM32_RFID_RC522_H
#define STM32_RFID_RC522_H

#include <stdbool.h>
#include <stdint.h>

/* SPI1 (3.3V only): PA4=CS, PA5=SCK, PA6=MISO, PA7=MOSI, PB0=RST */
void    rc522_init(void);
bool    rc522_is_present(void);
uint8_t rc522_get_version(void);
bool    rc522_poll_uid(uint8_t uid_out[4]);

#endif /* STM32_RFID_RC522_H */
