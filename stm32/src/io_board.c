#include "io_board.h"
#include "proto.h"
#include "stm32f401.h"

/* Inputs (5V-tolerant FT pins):
 *   PB8 = KY-037 sound sensor DO (active HIGH)
 *   PB9 = SN74LS14NC debounced button output
 * Outputs:
 *   PB12 = Relay
 *   PB13 = RGB R
 *   PB14 = RGB G
 *   PB15 = RGB B
 *   PA8  = Buzzer
 */
#define IO_SOUND_PIN    8U  /* PB8 */
#define IO_BTN_PIN      9U  /* PB9 */
#define IO_RELAY_PIN    12U /* PB12 */
#define IO_RGB_R_PIN    13U /* PB13 */
#define IO_RGB_G_PIN    14U /* PB14 */
#define IO_RGB_B_PIN    15U /* PB15 */
#define IO_BUZZER_PIN   8U  /* PA8 */

static uint8_t s_actuators_mask = 0U;
static bool    s_sound_latched = false;

static void config_input_pulldown(GPIO_TypeDef *port, uint32_t pin)
{
    port->MODER &= ~(3UL << (pin * 2U));
    port->PUPDR &= ~(3UL << (pin * 2U));
    port->PUPDR |=  (2UL << (pin * 2U));
}

static void config_output_low(GPIO_TypeDef *port, uint32_t pin)
{
    port->MODER &= ~(3UL << (pin * 2U));
    port->MODER |=  (1UL << (pin * 2U));
    port->OTYPER &= ~(1UL << pin);
    port->BSRR = (1UL << (pin + 16U));
}

static void write_pin(GPIO_TypeDef *port, uint32_t pin, bool high)
{
    port->BSRR = high ? (1UL << pin) : (1UL << (pin + 16U));
}

void io_board_init(void)
{
    RCC->AHB1ENR |= (RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN);
    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;

    config_input_pulldown(GPIOB, IO_SOUND_PIN);
    config_input_pulldown(GPIOB, IO_BTN_PIN);

    config_output_low(GPIOB, IO_RELAY_PIN);
    config_output_low(GPIOB, IO_RGB_R_PIN);
    config_output_low(GPIOB, IO_RGB_G_PIN);
    config_output_low(GPIOB, IO_RGB_B_PIN);

    /* PA8 = AF1 (TIM1_CH1) for 2 kHz passive buzzer PWM */
    GPIOA->MODER &= ~(3UL << (IO_BUZZER_PIN * 2U));
    GPIOA->MODER |=  (2UL << (IO_BUZZER_PIN * 2U));
    GPIOA->OTYPER &= ~(1UL << IO_BUZZER_PIN);
    GPIOA->OSPEEDR |= (2UL << (IO_BUZZER_PIN * 2U));
    GPIOA->AFR[1] &= ~(0xFUL << 0U);
    GPIOA->AFR[1] |=  (1UL << 0U);

    TIM1->CR1 = 0UL;
    TIM1->PSC = 83UL;   /* 84 MHz / 84 = 1 MHz */
    TIM1->ARR = 499UL;  /* 1 MHz / 500 = 2 kHz */
    TIM1->CCR1 = 0UL;   /* Start OFF */
    TIM1->CCMR1 = (6UL << 4) | (1UL << 3); /* PWM mode 1 + OC1PE */
    TIM1->CCER  = (1UL << 0);              /* CC1E */
    TIM1->BDTR  = (1UL << 15);             /* MOE */
    TIM1->EGR   = (1UL << 0);              /* UG */
    TIM1->CR1   = (1UL << 7) | (1UL << 0); /* ARPE | CEN */

    s_actuators_mask = 0U;
    s_sound_latched = false;
}

void io_board_poll(void)
{
    if ((GPIOB->IDR & (1UL << IO_SOUND_PIN)) != 0UL) {
        s_sound_latched = true;
    }
}

void io_board_set_actuators(uint8_t mask)
{
    s_actuators_mask = (uint8_t)(mask & (PROTO_ACT_RELAY | PROTO_ACT_RGB_R |
                                         PROTO_ACT_RGB_G | PROTO_ACT_RGB_B |
                                         PROTO_ACT_BUZZER));

    write_pin(GPIOB, IO_RELAY_PIN, (s_actuators_mask & PROTO_ACT_RELAY) != 0U);
    write_pin(GPIOB, IO_RGB_R_PIN, (s_actuators_mask & PROTO_ACT_RGB_R) != 0U);
    write_pin(GPIOB, IO_RGB_G_PIN, (s_actuators_mask & PROTO_ACT_RGB_G) != 0U);
    write_pin(GPIOB, IO_RGB_B_PIN, (s_actuators_mask & PROTO_ACT_RGB_B) != 0U);
    TIM1->CCR1 = ((s_actuators_mask & PROTO_ACT_BUZZER) != 0U) ? 250UL : 0UL;
}

uint8_t io_board_get_actuators(void)
{
    return s_actuators_mask;
}

bool io_board_take_sound_latch(void)
{
    bool val = s_sound_latched;
    s_sound_latched = false;
    return val;
}

bool io_board_get_button(void)
{
    return (GPIOB->IDR & (1UL << IO_BTN_PIN)) != 0UL;
}
