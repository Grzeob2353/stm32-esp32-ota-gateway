#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "stm32_worker.h"
#include "uart_link.h"
#include "wifi_ota_server.h"

static const char *TAG = "gateway_main";

void app_main(void)
{
    ESP_ERROR_CHECK(stm32_link_init());

    ESP_LOGI(TAG, "Resetting STM32 into application mode...");
    stm32_link_reset_run();

    ESP_ERROR_CHECK(wifi_ota_server_start());
    stm32_worker_set_telemetry_cb(wifi_ota_broadcast_telemetry);
    ESP_ERROR_CHECK(stm32_worker_start());

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));

        stm32_snapshot_t snap;
        stm32_worker_get_snapshot(&snap);
        if (snap.online) {
            if (snap.telem.rfid_uid_len == 4U) {
                ESP_LOGI(TAG, "Gateway [C0:Net/WS | C1:UART] STM32 v%u.%u.%u up=%lu dist=%u rfid=%02X%02X%02X%02X ok=%lu err=%lu",
                         snap.ver_maj, snap.ver_min, snap.ver_pat,
                         (unsigned long)snap.telem.uptime_ms,
                         (unsigned)snap.telem.distance_mm,
                         snap.telem.rfid_uid[0], snap.telem.rfid_uid[1],
                         snap.telem.rfid_uid[2], snap.telem.rfid_uid[3],
                         (unsigned long)snap.tx_ok_count,
                         (unsigned long)snap.tx_err_count);
            } else {
                ESP_LOGI(TAG, "Gateway [C0:Net/WS | C1:UART] STM32 v%u.%u.%u up=%lu dist=%u rc522_ver=0x%02X echo_irqs=%u ok=%lu err=%lu",
                         snap.ver_maj, snap.ver_min, snap.ver_pat,
                         (unsigned long)snap.telem.uptime_ms,
                         (unsigned)snap.telem.distance_mm,
                         (unsigned)snap.telem.rfid_uid[0],
                         (unsigned)snap.telem.rfid_uid[1],
                         (unsigned long)snap.tx_ok_count,
                         (unsigned long)snap.tx_err_count);
            }
        } else {
            ESP_LOGW(TAG, "Gateway [C0:Net/WS | C1:UART] STM32 offline/busy (ok=%lu err=%lu)",
                     (unsigned long)snap.tx_ok_count,
                     (unsigned long)snap.tx_err_count);
        }
    }
}
