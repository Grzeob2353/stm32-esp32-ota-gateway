#include "stm32_ota.h"
#include "uart_link.h"

#include "driver/uart.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string.h>

static const char *TAG = "stm32_ota";

#define AN3155_SYNC           0x7FU
#define AN3155_ACK            0x79U
#define AN3155_NACK           0x1FU

#define AN3155_CMD_GET_ID     0x02U
#define AN3155_CMD_READ_MEM   0x11U
#define AN3155_CMD_WRITE_MEM  0x31U
#define AN3155_CMD_EXT_ERASE  0x44U

/* STM32F401CCU6 (256 KB) Flash sector layout: 4x16K + 1x64K + 1x128K */
static const uint32_t s_f401_sector_sizes[] = {
    16UL * 1024UL,
    16UL * 1024UL,
    16UL * 1024UL,
    16UL * 1024UL,
    64UL * 1024UL,
    128UL * 1024UL,
};
#define NUM_F401_SECTORS (sizeof(s_f401_sector_sizes) / sizeof(s_f401_sector_sizes[0]))

static uint8_t xor_bytes(const uint8_t *data, size_t len)
{
    uint8_t x = 0U;
    for (size_t i = 0; i < len; ++i) {
        x ^= data[i];
    }
    return x;
}

static esp_err_t uart_read_exact(uint8_t *buf, size_t len, uint32_t timeout_ms)
{
    size_t offset = 0;
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);

    while (offset < len) {
        TickType_t now = xTaskGetTickCount();
        int32_t remaining = (int32_t)(deadline - now);
        if (remaining <= 0) {
            return ESP_ERR_TIMEOUT;
        }
        int got = uart_read_bytes(STM32_UART_PORT, buf + offset, len - offset,
                                  (TickType_t)remaining);
        if (got <= 0) {
            return ESP_ERR_TIMEOUT;
        }
        offset += (size_t)got;
    }
    return ESP_OK;
}

static esp_err_t an3155_wait_ack(uint32_t timeout_ms)
{
    uint8_t resp = 0;
    esp_err_t err = uart_read_exact(&resp, 1U, timeout_ms);
    if (err != ESP_OK) {
        return err;
    }
    if (resp == AN3155_ACK) {
        return ESP_OK;
    }
    if (resp == AN3155_NACK) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    ESP_LOGW(TAG, "Unexpected AN3155 byte: 0x%02X", resp);
    return ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t an3155_send_cmd(uint8_t cmd)
{
    uint8_t pkt[2] = { cmd, (uint8_t)(cmd ^ 0xFFU) };
    uart_flush_input(STM32_UART_PORT);
    int written = uart_write_bytes(STM32_UART_PORT, pkt, sizeof(pkt));
    if (written != (int)sizeof(pkt)) {
        return ESP_FAIL;
    }
    return an3155_wait_ack(500);
}

static esp_err_t an3155_send_addr(uint32_t addr)
{
    uint8_t pkt[5] = {
        (uint8_t)((addr >> 24) & 0xFFU),
        (uint8_t)((addr >> 16) & 0xFFU),
        (uint8_t)((addr >> 8) & 0xFFU),
        (uint8_t)(addr & 0xFFU),
        0U
    };
    pkt[4] = xor_bytes(pkt, 4U);

    int written = uart_write_bytes(STM32_UART_PORT, pkt, sizeof(pkt));
    if (written != (int)sizeof(pkt)) {
        return ESP_FAIL;
    }
    return an3155_wait_ack(500);
}

static esp_err_t an3155_sync(void)
{
    for (int attempt = 1; attempt <= 10; ++attempt) {
        uint8_t sync = AN3155_SYNC;
        uart_flush_input(STM32_UART_PORT);
        uart_write_bytes(STM32_UART_PORT, &sync, 1U);

        uint8_t resp = 0;
        if (uart_read_exact(&resp, 1U, 150) == ESP_OK) {
            if (resp == AN3155_ACK) {
                ESP_LOGI(TAG, "AN3155 sync OK (attempt %d)", attempt);
                return ESP_OK;
            }
            if (resp == AN3155_NACK) {
                ESP_LOGI(TAG, "AN3155 already synced (got NACK on 0x7F, attempt %d)", attempt);
                return ESP_OK;
            }
            ESP_LOGW(TAG, "AN3155 sync unexpected 0x%02X (attempt %d)", resp, attempt);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return ESP_ERR_TIMEOUT;
}

static esp_err_t an3155_get_id(uint16_t *out_pid)
{
    esp_err_t err = an3155_send_cmd(AN3155_CMD_GET_ID);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t len_minus_1 = 0;
    err = uart_read_exact(&len_minus_1, 1U, 500);
    if (err != ESP_OK) {
        return err;
    }

    size_t count = (size_t)len_minus_1 + 1U;
    if (count > 8U) {
        return ESP_ERR_INVALID_SIZE;
    }

    uint8_t pid_buf[8] = {0};
    err = uart_read_exact(pid_buf, count, 500);
    if (err != ESP_OK) {
        return err;
    }

    err = an3155_wait_ack(500);
    if (err != ESP_OK) {
        return err;
    }

    if (out_pid != NULL) {
        if (count >= 2U) {
            *out_pid = (uint16_t)(((uint16_t)pid_buf[0] << 8) | pid_buf[1]);
        } else {
            *out_pid = pid_buf[0];
        }
    }
    return ESP_OK;
}

static size_t calc_sectors_for_size(uint32_t image_size)
{
    uint32_t covered = 0;
    size_t count = 0;
    for (size_t i = 0; i < NUM_F401_SECTORS; ++i) {
        covered += s_f401_sector_sizes[i];
        count++;
        if (covered >= image_size) {
            break;
        }
    }
    return count;
}

static esp_err_t an3155_extended_erase_sectors(size_t sector_count)
{
    if (sector_count == 0 || sector_count > NUM_F401_SECTORS) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = an3155_send_cmd(AN3155_CMD_EXT_ERASE);
    if (err != ESP_OK) {
        return err;
    }

    /* Payload: [N-1 hi, N-1 lo, sec0 hi, sec0 lo, ..., xor_checksum] */
    uint8_t buf[2 + (NUM_F401_SECTORS * 2) + 1];
    size_t idx = 0;
    uint16_t n_minus_1 = (uint16_t)(sector_count - 1U);
    buf[idx++] = (uint8_t)((n_minus_1 >> 8) & 0xFFU);
    buf[idx++] = (uint8_t)(n_minus_1 & 0xFFU);

    for (size_t s = 0; s < sector_count; ++s) {
        buf[idx++] = 0x00U;
        buf[idx++] = (uint8_t)s;
    }
    buf[idx] = xor_bytes(buf, idx);
    idx++;

    int written = uart_write_bytes(STM32_UART_PORT, buf, idx);
    if (written != (int)idx) {
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Erasing %u STM32 Flash sectors...", (unsigned)sector_count);
    return an3155_wait_ack(15000);
}

static esp_err_t an3155_write_memory(uint32_t addr, const uint8_t *data, size_t len)
{
    if (len == 0 || len > 256U || (len % 4U) != 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = an3155_send_cmd(AN3155_CMD_WRITE_MEM);
    if (err != ESP_OK) {
        return err;
    }

    err = an3155_send_addr(addr);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t hdr = (uint8_t)(len - 1U);
    uint8_t csum = hdr ^ xor_bytes(data, len);

    if (uart_write_bytes(STM32_UART_PORT, &hdr, 1U) != 1 ||
        uart_write_bytes(STM32_UART_PORT, data, len) != (int)len ||
        uart_write_bytes(STM32_UART_PORT, &csum, 1U) != 1) {
        return ESP_FAIL;
    }

    return an3155_wait_ack(1000);
}

static esp_err_t an3155_read_memory(uint32_t addr, uint8_t *out_data, size_t len)
{
    if (len == 0 || len > 256U) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = an3155_send_cmd(AN3155_CMD_READ_MEM);
    if (err != ESP_OK) {
        return err;
    }

    err = an3155_send_addr(addr);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t n = (uint8_t)(len - 1U);
    uint8_t pkt[2] = { n, (uint8_t)(n ^ 0xFFU) };
    if (uart_write_bytes(STM32_UART_PORT, pkt, sizeof(pkt)) != (int)sizeof(pkt)) {
        return ESP_FAIL;
    }

    err = an3155_wait_ack(500);
    if (err != ESP_OK) {
        return err;
    }

    return uart_read_exact(out_data, len, 1000);
}

static void stm32_ota_end(stm32_ota_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    if (ctx->locked) {
        stm32_link_set_parity(false);
        stm32_link_reset_run();
        stm32_link_unlock();
        ctx->locked = false;
    }
    ctx->active = false;
}

esp_err_t stm32_ota_begin(stm32_ota_ctx_t *ctx, uint32_t image_size)
{
    if (ctx == NULL || image_size == 0U || image_size > STM32_FLASH_MAX_SIZE) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->base_addr = STM32_FLASH_BASE;
    ctx->expected_size = image_size;

    if (!stm32_link_lock(5000)) {
        ESP_LOGE(TAG, "Timed out waiting for UART2 lock");
        return ESP_ERR_TIMEOUT;
    }
    ctx->locked = true;

    /* Ask running STM32 app to jump to ROM bootloader; if already in bootloader
     * (e.g. manual BOOT0+NRST), log a warning and proceed with 0x7F sync. */
    esp_err_t err = stm32_link_enter_bootloader();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ENTER_BOOTLOADER cmd failed (%s); attempting AN3155 sync directly",
                 esp_err_to_name(err));
    }

    vTaskDelay(pdMS_TO_TICKS(30));

    err = stm32_link_set_parity(true);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to switch UART2 to 8E1: %s", esp_err_to_name(err));
        stm32_ota_end(ctx);
        return err;
    }

    err = an3155_sync();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "AN3155 sync failed: %s", esp_err_to_name(err));
        stm32_ota_end(ctx);
        return err;
    }

    err = an3155_get_id(&ctx->chip_pid);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "AN3155 GET_ID failed: %s", esp_err_to_name(err));
        stm32_ota_end(ctx);
        return err;
    }
    ESP_LOGI(TAG, "STM32 PID=0x%04X (expected 0x0423 for STM32F401xB/C)", ctx->chip_pid);

    size_t sectors = calc_sectors_for_size(image_size);
    err = an3155_extended_erase_sectors(sectors);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "AN3155 Extended Erase failed: %s", esp_err_to_name(err));
        stm32_ota_end(ctx);
        return err;
    }

    ctx->active = true;
    ESP_LOGI(TAG, "AN3155 ready for %lu bytes", (unsigned long)image_size);
    return ESP_OK;
}

esp_err_t stm32_ota_write(stm32_ota_ctx_t *ctx, const uint8_t *data, size_t len)
{
    if (ctx == NULL || !ctx->active || (len > 0 && data == NULL)) {
        return ESP_ERR_INVALID_STATE;
    }

    size_t offset = 0;
    while (offset < len) {
        size_t space = STM32_OTA_PAGE_SIZE - ctx->page_fill;
        size_t copy = len - offset;
        if (copy > space) {
            copy = space;
        }

        memcpy(ctx->page_buf + ctx->page_fill, data + offset, copy);
        ctx->page_fill += copy;
        offset += copy;

        if (ctx->page_fill == STM32_OTA_PAGE_SIZE) {
            uint32_t addr = ctx->base_addr + ctx->written_bytes;
            esp_err_t err = an3155_write_memory(addr, ctx->page_buf, STM32_OTA_PAGE_SIZE);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "Write failed at 0x%08lX: %s",
                         (unsigned long)addr, esp_err_to_name(err));
                return err;
            }
            ctx->write_crc32 = esp_rom_crc32_le(ctx->write_crc32, ctx->page_buf, STM32_OTA_PAGE_SIZE);
            ctx->written_bytes += STM32_OTA_PAGE_SIZE;
            ctx->page_fill = 0;
        }
    }

    return ESP_OK;
}

esp_err_t stm32_ota_finish(stm32_ota_ctx_t *ctx, bool verify)
{
    if (ctx == NULL || !ctx->active) {
        return ESP_ERR_INVALID_STATE;
    }

    if (ctx->page_fill > 0) {
        size_t padded = (ctx->page_fill + 3U) & ~3U;
        if (padded > STM32_OTA_PAGE_SIZE) {
            padded = STM32_OTA_PAGE_SIZE;
        }
        for (size_t i = ctx->page_fill; i < padded; ++i) {
            ctx->page_buf[i] = 0xFFU;
        }

        uint32_t addr = ctx->base_addr + ctx->written_bytes;
        esp_err_t err = an3155_write_memory(addr, ctx->page_buf, padded);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Final write failed at 0x%08lX: %s",
                     (unsigned long)addr, esp_err_to_name(err));
            stm32_ota_end(ctx);
            return err;
        }
        ctx->write_crc32 = esp_rom_crc32_le(ctx->write_crc32, ctx->page_buf, (uint32_t)padded);
        ctx->written_bytes += (uint32_t)padded;
        ctx->page_fill = 0;
    }

    if (verify) {
        ESP_LOGI(TAG, "Verifying %lu bytes via AN3155 Read Memory...",
                 (unsigned long)ctx->written_bytes);
        uint32_t read_crc32 = 0;
        uint8_t rd_buf[STM32_OTA_PAGE_SIZE];
        uint32_t off = 0;

        while (off < ctx->written_bytes) {
            uint32_t chunk = ctx->written_bytes - off;
            if (chunk > STM32_OTA_PAGE_SIZE) {
                chunk = STM32_OTA_PAGE_SIZE;
            }
            esp_err_t err = an3155_read_memory(ctx->base_addr + off, rd_buf, chunk);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "Readback failed at 0x%08lX: %s",
                         (unsigned long)(ctx->base_addr + off), esp_err_to_name(err));
                stm32_ota_end(ctx);
                return err;
            }
            read_crc32 = esp_rom_crc32_le(read_crc32, rd_buf, chunk);
            off += chunk;
        }

        if (read_crc32 != ctx->write_crc32) {
            ESP_LOGE(TAG, "CRC32 mismatch! written=0x%08lX read=0x%08lX",
                     (unsigned long)ctx->write_crc32, (unsigned long)read_crc32);
            stm32_ota_end(ctx);
            return ESP_ERR_INVALID_CRC;
        }
        ESP_LOGI(TAG, "Verification passed! CRC32=0x%08lX", (unsigned long)read_crc32);
    }

    stm32_ota_end(ctx);
    return ESP_OK;
}

void stm32_ota_abort(stm32_ota_ctx_t *ctx)
{
    if (ctx == NULL) {
        return;
    }
    if (ctx->locked) {
        ESP_LOGW(TAG, "Aborting OTA session and resetting STM32");
    }
    stm32_ota_end(ctx);
}
