#ifndef ESP32_UART_LINK_H
#define ESP32_UART_LINK_H

#include "esp_err.h"
#include "proto.h"

#include <stdbool.h>
#include <stdint.h>

/* ESP32 <-> STM32F401 wiring */
#define STM32_UART_PORT      UART_NUM_2
#define STM32_UART_TX_PIN    GPIO_NUM_17 /* -> STM32 PA10 (USART1_RX) */
#define STM32_UART_RX_PIN    GPIO_NUM_16 /* <- STM32 PA9  (USART1_TX) */
#define STM32_BOOT0_PIN      GPIO_NUM_18 /* -> STM32 BOOT0 (through 1 kOhm) */
#define STM32_NRST_PIN       GPIO_NUM_19 /* -> STM32 NRST (open-drain) */

#define STM32_UART_BAUD      115200
#define STM32_LINK_TIMEOUT   200U /* ms per attempt */
#define STM32_LINK_RETRIES   3U

esp_err_t stm32_link_init(void);
void      stm32_link_reset_run(void);
bool      stm32_link_lock(uint32_t timeout_ms);
void      stm32_link_unlock(void);
esp_err_t stm32_link_set_parity(bool even_parity);
esp_err_t stm32_link_enter_bootloader(void);

esp_err_t stm32_link_transact(uint8_t cmd,
                              const uint8_t *payload,
                              uint8_t len,
                              proto_frame_t *out_ack,
                              uint32_t timeout_ms,
                              uint8_t max_retries);

typedef struct {
    uint32_t uptime_ms;
    uint16_t distance_mm;
    bool     sound_detected;
    bool     button_pressed;
    uint8_t  rfid_uid_len;
    uint8_t  rfid_uid[4];
    uint8_t  actuators_mask;
} stm32_telemetry_t;

esp_err_t stm32_link_ping(void);
esp_err_t stm32_link_get_uptime(uint32_t *out_uptime_ms);
esp_err_t stm32_link_set_led(proto_led_mode_t mode, bool *out_led_on);
esp_err_t stm32_link_get_version(uint8_t *major, uint8_t *minor, uint8_t *patch);
esp_err_t stm32_link_get_telemetry(stm32_telemetry_t *out_telem);
esp_err_t stm32_link_set_actuators(uint8_t mask, uint8_t *out_applied);

#endif /* ESP32_UART_LINK_H */
