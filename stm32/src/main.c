#include "hcsr04.h"
#include "io_board.h"
#include "iwdg.h"
#include "proto.h"
#include "rfid_rc522.h"
#include "stm32f401.h"
#include "uart1.h"

#include <stdbool.h>
#include <stdint.h>

#ifndef FW_VERSION_MAJOR
#define FW_VERSION_MAJOR 0U
#endif
#ifndef FW_VERSION_MINOR
#define FW_VERSION_MINOR 3U
#endif
#ifndef FW_VERSION_PATCH
#define FW_VERSION_PATCH 2U
#endif

static volatile uint32_t s_uptime_ms = 0UL;
static bool     s_led_on = false;
static uint8_t  s_rfid_uid[4] = {0};
static uint8_t  s_rfid_uid_len = 0U;
static uint32_t s_rfid_last_seen_ms = 0UL;

void SysTick_Handler(void)
{
    s_uptime_ms++;
}

static void systick_init_1ms(void)
{
    SysTick->LOAD = (SYSCLK_HZ / 1000UL) - 1UL;
    SysTick->VAL = 0UL;
    SysTick->CTRL = SYSTICK_CTRL_CLKSOURCE | SYSTICK_CTRL_TICKINT | SYSTICK_CTRL_ENABLE;
}

/* Black Pill onboard LED is on PC13, active-LOW (0 = ON, 1 = OFF) */
static void led_init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN;

    /* PC13 output push-pull */
    GPIOC->MODER &= ~(3UL << (13U * 2U));
    GPIOC->MODER |=  (1UL << (13U * 2U));
    GPIOC->OTYPER &= ~(1UL << 13U);

    /* Start OFF (HIGH) */
    GPIOC->BSRR = (1UL << 13U);
    s_led_on = false;
}

static void led_set(bool on)
{
    s_led_on = on;
    if (on) {
        GPIOC->BSRR = (1UL << (13U + 16U)); /* Reset PC13 -> LOW -> LED ON */
    } else {
        GPIOC->BSRR = (1UL << 13U);         /* Set PC13 -> HIGH -> LED OFF */
    }
}

static void send_ack(uint8_t acked_cmd, const uint8_t *extra, uint8_t extra_len)
{
    uint8_t payload[PROTO_MAX_PAYLOAD];
    uint8_t tx_buf[PROTO_MAX_FRAME_SIZE];

    if (extra_len > (PROTO_MAX_PAYLOAD - 1U)) {
        return;
    }

    payload[0] = acked_cmd;
    for (uint8_t i = 0; i < extra_len; ++i) {
        payload[1U + i] = extra[i];
    }

    size_t n = proto_encode(PROTO_CMD_ACK, payload, (uint8_t)(1U + extra_len), tx_buf, sizeof(tx_buf));
    if (n > 0U) {
        uart1_write(tx_buf, n);
    }
}

static void send_nack(uint8_t nacked_cmd, proto_err_t err)
{
    uint8_t payload[2] = { nacked_cmd, (uint8_t)err };
    uint8_t tx_buf[PROTO_MAX_FRAME_SIZE];
    size_t n = proto_encode(PROTO_CMD_NACK, payload, sizeof(payload), tx_buf, sizeof(tx_buf));
    if (n > 0U) {
        uart1_write(tx_buf, n);
    }
}

static void reboot_to_rom_bootloader(void)
{
    /* Wait until ACK finishes shifting out on USART1 TX, then trigger a full
     * system reset with g_boot_magic set in .noinit RAM so IWDG is reset OFF
     * and SystemInit() jumps straight to 0x1FFF0000. */
    uart1_flush_tx();
    __asm volatile ("cpsid i");
    g_boot_magic = BOOT_MAGIC_VALUE;
    __asm volatile ("dsb");
    SCB->AIRCR = SCB_AIRCR_SYSRESETREQ;
    for (;;) {
    }
}

static void handle_frame(const proto_frame_t *frame)
{
    switch (frame->cmd) {
    case PROTO_CMD_PING:
        send_ack(PROTO_CMD_PING, NULL, 0U);
        break;

    case PROTO_CMD_GET_UPTIME: {
        uint8_t data[4];
        proto_put_u32_le(data, s_uptime_ms);
        send_ack(PROTO_CMD_GET_UPTIME, data, sizeof(data));
        break;
    }

    case PROTO_CMD_SET_LED: {
        if (frame->len != 1U) {
            send_nack(PROTO_CMD_SET_LED, PROTO_ERR_BAD_LEN);
            break;
        }
        uint8_t mode = frame->payload[0];
        if (mode == PROTO_LED_OFF) {
            led_set(false);
        } else if (mode == PROTO_LED_ON) {
            led_set(true);
        } else if (mode == PROTO_LED_TOGGLE) {
            led_set(!s_led_on);
        } else {
            send_nack(PROTO_CMD_SET_LED, PROTO_ERR_BAD_ARG);
            break;
        }
        uint8_t state = s_led_on ? 1U : 0U;
        send_ack(PROTO_CMD_SET_LED, &state, 1U);
        break;
    }

    case PROTO_CMD_GET_VERSION: {
        uint8_t ver[3] = { FW_VERSION_MAJOR, FW_VERSION_MINOR, FW_VERSION_PATCH };
        send_ack(PROTO_CMD_GET_VERSION, ver, sizeof(ver));
        break;
    }

    case PROTO_CMD_GET_TELEMETRY: {
        uint8_t data[14];
        uint32_t now = s_uptime_ms;
        proto_put_u32_le(&data[0], now);
        proto_put_u16_le(&data[4], hcsr04_get_distance_mm(now));
        data[6] = io_board_take_sound_latch() ? 1U : 0U;
        data[7] = io_board_get_button() ? 1U : 0U;
        data[8] = s_rfid_uid_len;
        if (s_rfid_uid_len == 0U) {
            data[9]  = rc522_get_version();
            data[10] = hcsr04_get_irq_count();
            data[11] = 0U;
            data[12] = 0U;
        } else {
            data[9]  = s_rfid_uid[0];
            data[10] = s_rfid_uid[1];
            data[11] = s_rfid_uid[2];
            data[12] = s_rfid_uid[3];
        }
        data[13] = (uint8_t)(io_board_get_actuators() | (s_led_on ? PROTO_ACT_PC13 : 0U));
        send_ack(PROTO_CMD_GET_TELEMETRY, data, sizeof(data));
        break;
    }

    case PROTO_CMD_SET_ACTUATORS: {
        if (frame->len != 1U) {
            send_nack(PROTO_CMD_SET_ACTUATORS, PROTO_ERR_BAD_LEN);
            break;
        }
        io_board_set_actuators(frame->payload[0]);
        uint8_t applied = io_board_get_actuators();
        send_ack(PROTO_CMD_SET_ACTUATORS, &applied, 1U);
        break;
    }

    case PROTO_CMD_ENTER_BOOTLOADER:
        send_ack(PROTO_CMD_ENTER_BOOTLOADER, NULL, 0U);
        reboot_to_rom_bootloader();
        break;

    default:
        send_nack(frame->cmd, PROTO_ERR_UNKNOWN_CMD);
        break;
    }
}

int main(void)
{
    systick_init_1ms();
    led_init();
    uart1_init(115200UL);
    io_board_init();
    hcsr04_init();
    rc522_init();
    iwdg_init();

    proto_parser_t parser;
    proto_frame_t frame;
    proto_parser_init(&parser);

    uint32_t last_hcsr04_ms = 0UL;
    uint32_t last_rfid_ms = 0UL;

    for (;;) {
        uint32_t now = s_uptime_ms;
        iwdg_kick();
        io_board_poll();

        if ((now - last_hcsr04_ms) >= 100UL) {
            last_hcsr04_ms = now;
            hcsr04_trigger(now);
        }

        if ((now - last_rfid_ms) >= 250UL) {
            last_rfid_ms = now;
            uint8_t uid[4];
            if (rc522_poll_uid(uid)) {
                for (uint32_t i = 0; i < 4U; ++i) {
                    s_rfid_uid[i] = uid[i];
                }
                s_rfid_uid_len = 4U;
                s_rfid_last_seen_ms = now;
            } else if (s_rfid_uid_len > 0U && (now - s_rfid_last_seen_ms) >= 2000UL) {
                s_rfid_uid_len = 0U;
                for (uint32_t i = 0; i < 4U; ++i) {
                    s_rfid_uid[i] = 0U;
                }
            }
        }

        uint8_t byte;
        while (uart1_read_byte(&byte)) {
            proto_parse_result_t res = proto_parser_feed(&parser, byte, &frame);
            if (res == PROTO_PARSE_FRAME_READY) {
                handle_frame(&frame);
            } else if (res == PROTO_PARSE_ERR_CRC) {
                send_nack(parser.frame.cmd, PROTO_ERR_BAD_CRC);
            } else if (res == PROTO_PARSE_ERR_LEN) {
                send_nack(parser.frame.cmd, PROTO_ERR_BAD_LEN);
            }
        }
    }
}
