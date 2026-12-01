#ifndef ESP32_WIFI_OTA_SERVER_H
#define ESP32_WIFI_OTA_SERVER_H

#include "esp_err.h"
#include "stm32_worker.h"

esp_err_t wifi_ota_server_start(void);
void      wifi_ota_broadcast_telemetry(const stm32_snapshot_t *snap);

#endif /* ESP32_WIFI_OTA_SERVER_H */
