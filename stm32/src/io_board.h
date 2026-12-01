#ifndef STM32_IO_BOARD_H
#define STM32_IO_BOARD_H

#include <stdbool.h>
#include <stdint.h>

void    io_board_init(void);
void    io_board_poll(void);
void    io_board_set_actuators(uint8_t mask);
uint8_t io_board_get_actuators(void);
bool    io_board_take_sound_latch(void);
bool    io_board_get_button(void);

#endif /* STM32_IO_BOARD_H */
