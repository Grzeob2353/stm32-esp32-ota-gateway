#include "hcsr04.h"
#include "stm32f401.h"

#include <stdbool.h>

#define HCSR04_TRIG_PIN 7U /* PB7 */
#define HCSR04_ECHO_PIN 6U /* PB6 (TIM4_CH1, AF2) */

static volatile uint16_t s_rise_cnt = 0U;
static volatile uint16_t s_distance_mm = 0xFFFFU;
static volatile bool     s_waiting_fall = false;
static volatile bool     s_has_echo = false;
static volatile uint32_t s_last_echo_ms = 0UL;
static volatile uint8_t  s_irq_count = 0U;
static uint32_t          s_now_ms_shadow = 0UL;

void hcsr04_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    RCC->APB1ENR |= RCC_APB1ENR_TIM4EN;

    /* PB7 = TRIG output push-pull, high speed, start LOW */
    GPIOB->MODER &= ~(3UL << (HCSR04_TRIG_PIN * 2U));
    GPIOB->MODER |=  (1UL << (HCSR04_TRIG_PIN * 2U));
    GPIOB->OTYPER &= ~(1UL << HCSR04_TRIG_PIN);
    GPIOB->OSPEEDR |= (2UL << (HCSR04_TRIG_PIN * 2U));
    GPIOB->BSRR = (1UL << (HCSR04_TRIG_PIN + 16U));

    /* PB6 = ECHO AF2 (TIM4_CH1) with pull-down so unwired pin stays LOW */
    GPIOB->MODER &= ~(3UL << (HCSR04_ECHO_PIN * 2U));
    GPIOB->MODER |=  (2UL << (HCSR04_ECHO_PIN * 2U));
    GPIOB->PUPDR &= ~(3UL << (HCSR04_ECHO_PIN * 2U));
    GPIOB->PUPDR |=  (2UL << (HCSR04_ECHO_PIN * 2U));
    GPIOB->AFR[0] &= ~(0xFUL << (HCSR04_ECHO_PIN * 4U));
    GPIOB->AFR[0] |=  (2UL << (HCSR04_ECHO_PIN * 4U));

    /* TIM4 runs at 84 MHz (APB1 x2): PSC = 83 -> 1 MHz (1 us per tick) */
    TIM4->CR1 = 0UL;
    TIM4->PSC = 83UL;
    TIM4->ARR = 0xFFFFUL;

    /* CH1 input capture on TI1 with 8-sample digital filter (IC1F=0011) */
    TIM4->CCMR1 = (1UL << 0) | (3UL << 4);
    /* Enable CH1 capture on both rising and falling edges (CC1E | CC1P | CC1NP) */
    TIM4->CCER  = (1UL << 0) | (1UL << 1) | (1UL << 3);

    TIM4->EGR  = (1UL << 0); /* Update event loads PSC */
    TIM4->SR   = 0UL;
    TIM4->DIER = (1UL << 1); /* CC1IE */
    TIM4->CR1  = (1UL << 0); /* CEN */

    nvic_enable_irq(TIM4_IRQn);
}

void hcsr04_trigger(uint32_t now_ms)
{
    s_now_ms_shadow = now_ms;
    s_waiting_fall = false;

    /* 15 us HIGH pulse on TRIG */
    GPIOB->BSRR = (1UL << HCSR04_TRIG_PIN);
    uint16_t start = (uint16_t)TIM4->CNT;
    while ((uint16_t)((uint16_t)TIM4->CNT - start) < 15U) {
    }
    GPIOB->BSRR = (1UL << (HCSR04_TRIG_PIN + 16U));
}

uint16_t hcsr04_get_distance_mm(uint32_t now_ms)
{
    if (!s_has_echo || (now_ms - s_last_echo_ms) > 300UL) {
        return 0xFFFFU;
    }
    return s_distance_mm;
}

uint8_t hcsr04_get_irq_count(void)
{
    return s_irq_count;
}

void TIM4_IRQHandler(void)
{
    uint32_t sr = TIM4->SR;
    if ((sr & (1UL << 1)) != 0UL) {
        s_irq_count++;
        uint16_t cap = (uint16_t)TIM4->CCR1;
        if ((GPIOB->IDR & (1UL << HCSR04_ECHO_PIN)) != 0UL) {
            s_rise_cnt = cap;
            s_waiting_fall = true;
        } else if (s_waiting_fall) {
            s_waiting_fall = false;
            uint16_t pulse_us = (uint16_t)(cap - s_rise_cnt);
            uint32_t mm = ((uint32_t)pulse_us * 343UL) / 2000UL;
            if (mm >= 10UL && mm <= 4500UL) {
                s_distance_mm = (uint16_t)mm;
                s_has_echo = true;
                s_last_echo_ms = s_now_ms_shadow;
            }
        }
        TIM4->SR = ~(1UL << 1) & ~(1UL << 9);
    }
}
