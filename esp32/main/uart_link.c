#include "uart_link.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "stm32_link";
static SemaphoreHandle_t s_uart_mutex = NULL;

esp_err_t stm32_link_init(void)
{
    /* BOOT0 = push-pull LOW (normal Flash boot) */
    gpio_config_t boot0_cfg = {
        .pin_bit_mask = (1ULL << STM32_BOOT0_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&boot0_cfg);
    if (err != ESP_OK) {
        return err;
    }
    gpio_set_level(STM32_BOOT0_PIN, 0);

    /* NRST = open-drain HIGH (released; STM32 has internal pull-up on NRST) */
    gpio_config_t nrst_cfg = {
        .pin_bit_mask = (1ULL << STM32_NRST_PIN),
        .mode = GPIO_MODE_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&nrst_cfg);
    if (err != ESP_OK) {
        return err;
    }
    gpio_set_level(STM32_NRST_PIN, 1);

    /* UART2: 115200 8N1 for application binary protocol */
    const uart_config_t uart_cfg = {
        .baud_rate = STM32_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    err = uart_driver_install(STM32_UART_PORT, 1024, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        return err;
    }
    err = uart_param_config(STM32_UART_PORT, &uart_cfg);
    if (err != ESP_OK) {
        return err;
    }
    err = uart_set_pin(STM32_UART_PORT, STM32_UART_TX_PIN, STM32_UART_RX_PIN,
                       UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        return err;
    }

    if (s_uart_mutex == NULL) {
        s_uart_mutex = xSemaphoreCreateMutex();
        if (s_uart_mutex == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    ESP_LOGI(TAG, "UART2 initialized (TX=GPIO%d, RX=GPIO%d, %d 8N1)",
             STM32_UART_TX_PIN, STM32_UART_RX_PIN, STM32_UART_BAUD);
    return ESP_OK;
}

bool stm32_link_lock(uint32_t timeout_ms)
{
    if (s_uart_mutex == NULL) {
        return false;
    }
    return xSemaphoreTake(s_uart_mutex, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void stm32_link_unlock(void)
{
    if (s_uart_mutex != NULL) {
        xSemaphoreGive(s_uart_mutex);
    }
}

esp_err_t stm32_link_set_parity(bool even_parity)
{
    uart_wait_tx_done(STM32_UART_PORT, pdMS_TO_TICKS(100));
    esp_err_t err = uart_set_parity(STM32_UART_PORT,
                                    even_parity ? UART_PARITY_EVEN : UART_PARITY_DISABLE);
    if (err == ESP_OK) {
        uart_flush_input(STM32_UART_PORT);
    }
    return err;
}

esp_err_t stm32_link_enter_bootloader(void)
{
    return stm32_link_transact(PROTO_CMD_ENTER_BOOTLOADER, NULL, 0U, NULL, 300U, 2U);
}

void stm32_link_reset_run(void)
{
    gpio_set_level(STM32_BOOT0_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(STM32_NRST_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(STM32_NRST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
    uart_flush_input(STM32_UART_PORT);
}

esp_err_t stm32_link_transact(uint8_t cmd,
                              const uint8_t *payload,
                              uint8_t len,
                              proto_frame_t *out_ack,
                              uint32_t timeout_ms,
                              uint8_t max_retries)
{
    uint8_t tx_buf[PROTO_MAX_FRAME_SIZE];
    size_t tx_len = proto_encode(cmd, payload, len, tx_buf, sizeof(tx_buf));
    if (tx_len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    if (max_retries == 0U) {
        max_retries = 1U;
    }

    for (uint8_t attempt = 1; attempt <= max_retries; ++attempt) {
        uart_flush_input(STM32_UART_PORT);
        int written = uart_write_bytes(STM32_UART_PORT, tx_buf, tx_len);
        if (written != (int)tx_len) {
            ESP_LOGW(TAG, "UART write incomplete (%d/%u)", written, (unsigned)tx_len);
            continue;
        }

        proto_parser_t parser;
        proto_frame_t frame;
        proto_parser_init(&parser);

        TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
        bool retry = false;

        while (!retry) {
            TickType_t now = xTaskGetTickCount();
            if ((int32_t)(deadline - now) <= 0) {
                ESP_LOGW(TAG, "CMD 0x%02X timeout (attempt %u/%u)", cmd, attempt, max_retries);
                break;
            }

            uint8_t rx_byte = 0;
            int got = uart_read_bytes(STM32_UART_PORT, &rx_byte, 1, deadline - now);
            if (got <= 0) {
                ESP_LOGW(TAG, "CMD 0x%02X timeout (attempt %u/%u)", cmd, attempt, max_retries);
                break;
            }

            proto_parse_result_t res = proto_parser_feed(&parser, rx_byte, &frame);
            if (res == PROTO_PARSE_FRAME_READY) {
                if (frame.cmd == PROTO_CMD_ACK && frame.len >= 1U && frame.payload[0] == cmd) {
                    if (out_ack) {
                        *out_ack = frame;
                    }
                    return ESP_OK;
                }
                if (frame.cmd == PROTO_CMD_NACK && frame.len >= 2U && frame.payload[0] == cmd) {
                    ESP_LOGW(TAG, "CMD 0x%02X NACK err=0x%02X (attempt %u/%u)",
                             cmd, frame.payload[1], attempt, max_retries);
                    retry = true;
                }
            } else if (res == PROTO_PARSE_ERR_CRC || res == PROTO_PARSE_ERR_LEN) {
                ESP_LOGW(TAG, "CMD 0x%02X RX parse error=%d (attempt %u/%u)",
                         cmd, (int)res, attempt, max_retries);
                retry = true;
            }
        }
    }

    return ESP_ERR_TIMEOUT;
}

esp_err_t stm32_link_ping(void)
{
    return stm32_link_transact(PROTO_CMD_PING, NULL, 0U, NULL,
                               STM32_LINK_TIMEOUT, STM32_LINK_RETRIES);
}

esp_err_t stm32_link_get_uptime(uint32_t *out_uptime_ms)
{
    if (!out_uptime_ms) {
        return ESP_ERR_INVALID_ARG;
    }

    proto_frame_t ack;
    esp_err_t err = stm32_link_transact(PROTO_CMD_GET_UPTIME, NULL, 0U, &ack,
                                        STM32_LINK_TIMEOUT, STM32_LINK_RETRIES);
    if (err != ESP_OK) {
        return err;
    }
    if (ack.len != 5U) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    *out_uptime_ms = proto_get_u32_le(&ack.payload[1]);
    return ESP_OK;
}

esp_err_t stm32_link_set_led(proto_led_mode_t mode, bool *out_led_on)
{
    uint8_t arg = (uint8_t)mode;
    proto_frame_t ack;
    esp_err_t err = stm32_link_transact(PROTO_CMD_SET_LED, &arg, 1U, &ack,
                                        STM32_LINK_TIMEOUT, STM32_LINK_RETRIES);
    if (err != ESP_OK) {
        return err;
    }
    if (ack.len != 2U) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (out_led_on) {
        *out_led_on = (ack.payload[1] != 0U);
    }
    return ESP_OK;
}

esp_err_t stm32_link_get_version(uint8_t *major, uint8_t *minor, uint8_t *patch)
{
    proto_frame_t ack;
    esp_err_t err = stm32_link_transact(PROTO_CMD_GET_VERSION, NULL, 0U, &ack,
                                        STM32_LINK_TIMEOUT, STM32_LINK_RETRIES);
    if (err != ESP_OK) {
        return err;
    }
    if (ack.len != 4U) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (major) {
        *major = ack.payload[1];
    }
    if (minor) {
        *minor = ack.payload[2];
    }
    if (patch) {
        *patch = ack.payload[3];
    }
    return ESP_OK;
}

esp_err_t stm32_link_get_telemetry(stm32_telemetry_t *out_telem)
{
    if (!out_telem) {
        return ESP_ERR_INVALID_ARG;
    }

    proto_frame_t ack;
    esp_err_t err = stm32_link_transact(PROTO_CMD_GET_TELEMETRY, NULL, 0U, &ack,
                                        STM32_LINK_TIMEOUT, STM32_LINK_RETRIES);
    if (err != ESP_OK) {
        return err;
    }
    if (ack.len != PROTO_TELEMETRY_ACK_LEN) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    out_telem->uptime_ms      = proto_get_u32_le(&ack.payload[1]);
    out_telem->distance_mm    = proto_get_u16_le(&ack.payload[5]);
    out_telem->sound_detected = (ack.payload[7] != 0U);
    out_telem->button_pressed = (ack.payload[8] != 0U);
    out_telem->rfid_uid_len   = ack.payload[9];
    for (int i = 0; i < 4; ++i) {
        out_telem->rfid_uid[i] = ack.payload[10 + i];
    }
    out_telem->actuators_mask = ack.payload[14];
    return ESP_OK;
}

esp_err_t stm32_link_set_actuators(uint8_t mask, uint8_t *out_applied)
{
    proto_frame_t ack;
    esp_err_t err = stm32_link_transact(PROTO_CMD_SET_ACTUATORS, &mask, 1U, &ack,
                                        STM32_LINK_TIMEOUT, STM32_LINK_RETRIES);
    if (err != ESP_OK) {
        return err;
    }
    if (ack.len != 2U) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (out_applied) {
        *out_applied = ack.payload[1];
    }
    return ESP_OK;
}
