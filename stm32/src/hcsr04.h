#ifndef STM32_HCSR04_H
#define STM32_HCSR04_H

#include <stdint.h>

/* PB7 = TRIG (output), PB6 = ECHO (TIM4_CH1 input capture, 5V-tolerant FT) */
void     hcsr04_init(void);
void     hcsr04_trigger(uint32_t now_ms);
uint16_t hcsr04_get_distance_mm(uint32_t now_ms);
uint8_t  hcsr04_get_irq_count(void);

#endif /* STM32_HCSR04_H */
