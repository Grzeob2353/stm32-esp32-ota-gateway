#ifndef ESP32_STM32_OTA_H
#define ESP32_STM32_OTA_H

#include "esp_err.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STM32_FLASH_BASE      0x08000000UL
#define STM32_FLASH_MAX_SIZE  (256UL * 1024UL)
#define STM32_OTA_PAGE_SIZE   256U

typedef struct {
    bool     active;
    bool     locked;
    uint32_t base_addr;
    uint32_t expected_size;
    uint32_t written_bytes;
    uint32_t write_crc32;
    uint16_t chip_pid;
    uint8_t  page_buf[STM32_OTA_PAGE_SIZE];
    size_t   page_fill;
} stm32_ota_ctx_t;

esp_err_t stm32_ota_begin(stm32_ota_ctx_t *ctx, uint32_t image_size);
esp_err_t stm32_ota_write(stm32_ota_ctx_t *ctx, const uint8_t *data, size_t len);
esp_err_t stm32_ota_finish(stm32_ota_ctx_t *ctx, bool verify);
void      stm32_ota_abort(stm32_ota_ctx_t *ctx);

#endif /* ESP32_STM32_OTA_H */
