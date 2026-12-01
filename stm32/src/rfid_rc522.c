#include "rfid_rc522.h"
#include "stm32f401.h"

#include <stddef.h>

/* Pins */
#define RC522_CS_PIN    4U /* PA4 */
#define RC522_SCK_PIN   5U /* PA5 (AF5) */
#define RC522_MISO_PIN  6U /* PA6 (AF5) */
#define RC522_MOSI_PIN  7U /* PA7 (AF5) */
#define RC522_RST_PIN   0U /* PB0 */

/* SPI1 SR bits */
#define SPI_SR_RXNE     (1UL << 0)
#define SPI_SR_TXE      (1UL << 1)
#define SPI_SR_BSY      (1UL << 7)

/* MFRC522 registers */
#define REG_COMMAND     0x01U
#define REG_COMIEN      0x02U
#define REG_COMIRQ      0x04U
#define REG_ERROR       0x06U
#define REG_FIFODATA    0x09U
#define REG_FIFOLEVEL   0x0AU
#define REG_CONTROL     0x0CU
#define REG_BITFRAMING  0x0DU
#define REG_COLL        0x0EU
#define REG_MODE        0x11U
#define REG_TXMODE      0x12U
#define REG_RXMODE      0x13U
#define REG_TXCONTROL   0x14U
#define REG_TXASK       0x15U
#define REG_MODWIDTH    0x24U
#define REG_RFCFG       0x26U
#define REG_TMODE       0x2AU
#define REG_TPRESCALER  0x2BU
#define REG_TRELOAD_H   0x2CU
#define REG_TRELOAD_L   0x2DU
#define REG_VERSION     0x37U

/* MFRC522 commands */
#define PCD_IDLE        0x00U
#define PCD_TRANSCEIVE  0x0CU
#define PCD_SOFTRESET   0x0FU

#define PICC_REQIDL     0x26U
#define PICC_WUPA       0x52U
#define PICC_ANTICOLL   0x93U

static bool    s_present = false;
static uint8_t s_last_version = 0U;

static void delay_cycles(volatile uint32_t count)
{
    while (count-- > 0UL) {
    }
}

static inline void cs_low(void)
{
    GPIOA->BSRR = (1UL << (RC522_CS_PIN + 16U));
}

static inline void cs_high(void)
{
    GPIOA->BSRR = (1UL << RC522_CS_PIN);
}

static uint8_t spi1_xfer(uint8_t tx)
{
    uint32_t timeout = 20000UL;
    while (((SPI1->SR & SPI_SR_TXE) == 0UL) && (timeout-- > 0UL)) {
    }
    if (timeout == 0UL) {
        return 0xFFU;
    }

    *(volatile uint8_t *)&SPI1->DR = tx;

    timeout = 20000UL;
    while (((SPI1->SR & SPI_SR_RXNE) == 0UL) && (timeout-- > 0UL)) {
    }
    if (timeout == 0UL) {
        return 0xFFU;
    }
    return *(volatile uint8_t *)&SPI1->DR;
}

static void spi1_wait_not_busy(void)
{
    uint32_t timeout = 20000UL;
    while (((SPI1->SR & SPI_SR_BSY) != 0UL) && (timeout-- > 0UL)) {
    }
}

static void rc522_write_reg(uint8_t reg, uint8_t val)
{
    cs_low();
    spi1_xfer((uint8_t)((reg << 1) & 0x7EU));
    spi1_xfer(val);
    spi1_wait_not_busy();
    cs_high();
}

static uint8_t rc522_read_reg(uint8_t reg)
{
    cs_low();
    spi1_xfer((uint8_t)(((reg << 1) & 0x7EU) | 0x80U));
    uint8_t val = spi1_xfer(0x00U);
    spi1_wait_not_busy();
    cs_high();
    return val;
}

static void rc522_set_bits(uint8_t reg, uint8_t mask)
{
    rc522_write_reg(reg, (uint8_t)(rc522_read_reg(reg) | mask));
}

static void rc522_clear_bits(uint8_t reg, uint8_t mask)
{
    rc522_write_reg(reg, (uint8_t)(rc522_read_reg(reg) & (uint8_t)(~mask)));
}

static void rc522_configure(void)
{
    rc522_write_reg(REG_COMMAND, PCD_SOFTRESET);
    delay_cycles(800000UL);

    rc522_write_reg(REG_TXMODE, 0x00U);
    rc522_write_reg(REG_RXMODE, 0x00U);
    rc522_write_reg(REG_MODWIDTH, 0x26U);

    rc522_write_reg(REG_TMODE, 0x80U);
    rc522_write_reg(REG_TPRESCALER, 0xA9U);
    rc522_write_reg(REG_TRELOAD_H, 0x03U);
    rc522_write_reg(REG_TRELOAD_L, 0xE8U);
    rc522_write_reg(REG_TXASK, 0x40U);
    rc522_write_reg(REG_MODE, 0x3DU);
    rc522_write_reg(REG_RFCFG, 0x70U); /* Max 48 dB Rx gain */

    if ((rc522_read_reg(REG_TXCONTROL) & 0x03U) != 0x03U) {
        rc522_set_bits(REG_TXCONTROL, 0x03U);
    }
}

void rc522_init(void)
{
    RCC->AHB1ENR |= (RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN);
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;

    /* PA4 = CS push-pull, idle HIGH */
    GPIOA->MODER &= ~(3UL << (RC522_CS_PIN * 2U));
    GPIOA->MODER |=  (1UL << (RC522_CS_PIN * 2U));
    GPIOA->OSPEEDR |= (2UL << (RC522_CS_PIN * 2U));
    cs_high();

    /* PB0 = RST push-pull, reset pulse */
    GPIOB->MODER &= ~(3UL << (RC522_RST_PIN * 2U));
    GPIOB->MODER |=  (1UL << (RC522_RST_PIN * 2U));
    GPIOB->BSRR = (1UL << (RC522_RST_PIN + 16U));
    delay_cycles(800000UL);
    GPIOB->BSRR = (1UL << RC522_RST_PIN);
    delay_cycles(800000UL);

    /* PA5 (SCK), PA6 (MISO), PA7 (MOSI) -> AF5 */
    GPIOA->MODER &= ~((3UL << (RC522_SCK_PIN * 2U)) |
                      (3UL << (RC522_MISO_PIN * 2U)) |
                      (3UL << (RC522_MOSI_PIN * 2U)));
    GPIOA->MODER |=  ((2UL << (RC522_SCK_PIN * 2U)) |
                      (2UL << (RC522_MISO_PIN * 2U)) |
                      (2UL << (RC522_MOSI_PIN * 2U)));
    GPIOA->OSPEEDR |= ((2UL << (RC522_SCK_PIN * 2U)) |
                       (2UL << (RC522_MISO_PIN * 2U)) |
                       (2UL << (RC522_MOSI_PIN * 2U)));
    /* Pull-down on MISO so unconnected line reads 0x00 cleanly */
    GPIOA->PUPDR &= ~(3UL << (RC522_MISO_PIN * 2U));
    GPIOA->PUPDR |=  (2UL << (RC522_MISO_PIN * 2U));

    GPIOA->AFR[0] &= ~((0xFUL << (RC522_SCK_PIN * 4U)) |
                       (0xFUL << (RC522_MISO_PIN * 4U)) |
                       (0xFUL << (RC522_MOSI_PIN * 4U)));
    GPIOA->AFR[0] |=  ((5UL << (RC522_SCK_PIN * 4U)) |
                       (5UL << (RC522_MISO_PIN * 4U)) |
                       (5UL << (RC522_MOSI_PIN * 4U)));

    /* SPI1: Master, 8-bit, Mode 0, BR=/64 (1.31 MHz @ 84 MHz APB2), SSM | SSI | SPE */
    SPI1->CR1 = (5UL << 3) | (1UL << 2) | (1UL << 8) | (1UL << 9) | (1UL << 6);
    SPI1->CR2 = 0UL;

    s_last_version = rc522_read_reg(REG_VERSION);
    s_present = (s_last_version != 0x00U && s_last_version != 0xFFU);
    if (s_present) {
        rc522_configure();
    }
}

bool rc522_is_present(void)
{
    return s_present;
}

uint8_t rc522_get_version(void)
{
    return s_last_version;
}

static bool rc522_transceive(const uint8_t *tx, size_t tx_len,
                             uint8_t *rx, size_t rx_cap, size_t *rx_len,
                             uint8_t valid_bits_last_byte)
{
    rc522_write_reg(REG_COMMAND, PCD_IDLE);
    rc522_write_reg(REG_COMIRQ, 0x7FU);
    rc522_set_bits(REG_FIFOLEVEL, 0x80U); /* Flush FIFO */

    for (size_t i = 0; i < tx_len; ++i) {
        rc522_write_reg(REG_FIFODATA, tx[i]);
    }

    rc522_write_reg(REG_BITFRAMING, (uint8_t)(valid_bits_last_byte & 0x07U));
    rc522_write_reg(REG_COMMAND, PCD_TRANSCEIVE);
    rc522_set_bits(REG_BITFRAMING, 0x80U); /* StartSend */

    uint32_t timeout = 40000UL;
    uint8_t irq = 0U;
    while (timeout-- > 0UL) {
        irq = rc522_read_reg(REG_COMIRQ);
        if ((irq & 0x30U) != 0U) { /* RxIRq or IdleIRq */
            break;
        }
        if ((irq & 0x01U) != 0U) { /* TimerIRq */
            rc522_clear_bits(REG_BITFRAMING, 0x80U);
            return false;
        }
    }
    rc522_clear_bits(REG_BITFRAMING, 0x80U);
    if (timeout == 0UL) {
        return false;
    }

    if ((rc522_read_reg(REG_ERROR) & 0x1BU) != 0U) {
        return false;
    }

    uint8_t fifo_bytes = rc522_read_reg(REG_FIFOLEVEL);
    if (fifo_bytes > rx_cap) {
        fifo_bytes = (uint8_t)rx_cap;
    }
    for (uint8_t i = 0; i < fifo_bytes; ++i) {
        rx[i] = rc522_read_reg(REG_FIFODATA);
    }
    if (rx_len != NULL) {
        *rx_len = fifo_bytes;
    }
    return true;
}

bool rc522_poll_uid(uint8_t uid_out[4])
{
    if (!s_present) {
        s_last_version = rc522_read_reg(REG_VERSION);
        if (s_last_version == 0x00U || s_last_version == 0xFFU) {
            return false;
        }
        s_present = true;
        rc522_configure();
    }

    rc522_clear_bits(REG_COLL, 0x80U);

    uint8_t wupa = PICC_WUPA;
    uint8_t atqa[2] = {0};
    size_t rx_len = 0;
    if (!rc522_transceive(&wupa, 1U, atqa, sizeof(atqa), &rx_len, 7U) || rx_len != 2U) {
        return false;
    }

    uint8_t anticoll[2] = { PICC_ANTICOLL, 0x20U };
    uint8_t resp[5] = {0};
    if (!rc522_transceive(anticoll, sizeof(anticoll), resp, sizeof(resp), &rx_len, 0U) || rx_len != 5U) {
        return false;
    }

    uint8_t bcc = (uint8_t)(resp[0] ^ resp[1] ^ resp[2] ^ resp[3]);
    if (bcc != resp[4]) {
        return false;
    }

    for (size_t i = 0; i < 4U; ++i) {
        uid_out[i] = resp[i];
    }
    return true;
}
