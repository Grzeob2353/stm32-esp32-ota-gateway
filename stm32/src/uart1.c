#include "uart1.h"
#include "stm32f401.h"

#define UART1_RX_BUF_SIZE 512U /* Must be a power of 2 */
#define UART1_RX_BUF_MASK (UART1_RX_BUF_SIZE - 1U)

static volatile uint8_t  s_rx_buf[UART1_RX_BUF_SIZE];
static volatile uint16_t s_rx_head = 0U;
static volatile uint16_t s_rx_tail = 0U;

void uart1_init(uint32_t baudrate)
{
    /* Enable GPIOA and USART1 clocks */
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;

    /* PA9 = USART1_TX (AF7), PA10 = USART1_RX (AF7) */
    GPIOA->MODER &= ~((3UL << (9U * 2U)) | (3UL << (10U * 2U)));
    GPIOA->MODER |=  ((2UL << (9U * 2U)) | (2UL << (10U * 2U)));

    /* High speed on PA9/PA10 */
    GPIOA->OSPEEDR |= ((2UL << (9U * 2U)) | (2UL << (10U * 2U)));

    /* Pull-up on PA10 (RX) to avoid floating noise */
    GPIOA->PUPDR &= ~((3UL << (9U * 2U)) | (3UL << (10U * 2U)));
    GPIOA->PUPDR |=  (1UL << (10U * 2U));

    /* AFR[1] covers pins 8..15: PA9 is bits [7:4], PA10 is bits [11:8], AF7 = 7 */
    GPIOA->AFR[1] &= ~((0xFUL << 4U) | (0xFUL << 8U));
    GPIOA->AFR[1] |=  ((7UL << 4U) | (7UL << 8U));

    /* Disable USART1 before configuring */
    USART1->CR1 = 0UL;
    USART1->CR2 = 0UL;
    USART1->CR3 = 0UL;

    /* 8N1, OVER8=0: BRR = round(APB2_CLK / baudrate) */
    USART1->BRR = (APB2_CLK_HZ + (baudrate / 2UL)) / baudrate;

    /* Enable RX, TX, RXNE interrupt, and USART */
    USART1->CR1 = USART_CR1_RE | USART_CR1_TE | USART_CR1_RXNEIE | USART_CR1_UE;

    nvic_enable_irq(USART1_IRQn);
}

void uart1_write_byte(uint8_t byte)
{
    while ((USART1->SR & USART_SR_TXE) == 0UL) {
    }
    USART1->DR = byte;
}

void uart1_write(const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; ++i) {
        uart1_write_byte(data[i]);
    }
}

void uart1_flush_tx(void)
{
    while ((USART1->SR & USART_SR_TC) == 0UL) {
    }
}

bool uart1_read_byte(uint8_t *out_byte)
{
    if (s_rx_head == s_rx_tail) {
        return false;
    }
    *out_byte = s_rx_buf[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1U) & UART1_RX_BUF_MASK);
    return true;
}

void USART1_IRQHandler(void)
{
    uint32_t sr = USART1->SR;
    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) != 0UL) {
        uint8_t byte = (uint8_t)(USART1->DR & 0xFFU);
        if ((sr & USART_SR_RXNE) != 0UL) {
            uint16_t next_head = (uint16_t)((s_rx_head + 1U) & UART1_RX_BUF_MASK);
            if (next_head != s_rx_tail) {
                s_rx_buf[s_rx_head] = byte;
                s_rx_head = next_head;
            }
        }
    }
}
