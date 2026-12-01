#include "stm32_worker.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <string.h>

static const char *TAG = "stm32_worker";

static QueueHandle_t               s_cmd_queue = NULL;
static SemaphoreHandle_t           s_snap_mutex = NULL;
static stm32_snapshot_t            s_snapshot;
static bool                        s_ver_valid = false;
static stm32_worker_telemetry_cb_t s_telem_cb = NULL;

static void execute_queued_cmd(const stm32_cmd_msg_t *cmd,
                               uint32_t *ok_cnt,
                               uint32_t *err_cnt)
{
    esp_err_t err = ESP_OK;
    if (cmd->type == STM32_CMD_TOGGLE_LED) {
        err = stm32_link_set_led(PROTO_LED_TOGGLE, NULL);
    } else if (cmd->type == STM32_CMD_SET_ACTUATORS) {
        err = stm32_link_set_actuators(cmd->value, NULL);
    }

    if (err == ESP_OK) {
        (*ok_cnt)++;
    } else {
        (*err_cnt)++;
        ESP_LOGW(TAG, "Queued cmd=%d failed: %s", (int)cmd->type, esp_err_to_name(err));
    }
}

static void stm32_worker_task(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "UART worker task running on Core %d", xPortGetCoreID());

    for (;;) {
        stm32_cmd_msg_t peek_cmd;
        (void)xQueuePeek(s_cmd_queue, &peek_cmd, pdMS_TO_TICKS(250));

        if (!stm32_link_lock(30)) {
            /* UART2 busy (OTA in progress), skip poll */
            continue;
        }

        uint32_t ok_delta = 0;
        uint32_t err_delta = 0;

        stm32_cmd_msg_t cmd;
        while (xQueueReceive(s_cmd_queue, &cmd, 0) == pdTRUE) {
            execute_queued_cmd(&cmd, &ok_delta, &err_delta);
        }

        bool need_ver = false;
        xSemaphoreTake(s_snap_mutex, portMAX_DELAY);
        need_ver = (!s_ver_valid || !s_snapshot.online);
        xSemaphoreGive(s_snap_mutex);

        uint8_t maj = 0, min = 0, pat = 0;
        bool got_ver = false;
        if (need_ver) {
            if (stm32_link_get_version(&maj, &min, &pat) == ESP_OK) {
                got_ver = true;
                ok_delta++;
            } else {
                err_delta++;
            }
        }

        stm32_telemetry_t telem = {0};
        esp_err_t telem_err = stm32_link_get_telemetry(&telem);
        if (telem_err == ESP_OK) {
            ok_delta++;
        } else {
            err_delta++;
        }

        stm32_link_unlock();

        stm32_snapshot_t snap_copy;
        xSemaphoreTake(s_snap_mutex, portMAX_DELAY);
        if (got_ver) {
            if (!s_ver_valid || s_snapshot.ver_maj != maj ||
                s_snapshot.ver_min != min || s_snapshot.ver_pat != pat) {
                ESP_LOGI(TAG, "STM32 connected on Core %d! Firmware: v%u.%u.%u",
                         xPortGetCoreID(), maj, min, pat);
            }
            s_snapshot.ver_maj = maj;
            s_snapshot.ver_min = min;
            s_snapshot.ver_pat = pat;
            s_ver_valid = true;
        }
        if (telem_err == ESP_OK) {
            s_snapshot.online = true;
            s_snapshot.telem = telem;
        } else {
            s_snapshot.online = false;
        }
        s_snapshot.tx_ok_count += ok_delta;
        s_snapshot.tx_err_count += err_delta;
        snap_copy = s_snapshot;
        stm32_worker_telemetry_cb_t cb = s_telem_cb;
        xSemaphoreGive(s_snap_mutex);

        if (cb != NULL) {
            cb(&snap_copy);
        }
    }
}

esp_err_t stm32_worker_start(void)
{
    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_snapshot.telem.distance_mm = 0xFFFFU;
    s_ver_valid = false;

    if (s_cmd_queue == NULL) {
        s_cmd_queue = xQueueCreate(16, sizeof(stm32_cmd_msg_t));
        if (s_cmd_queue == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    if (s_snap_mutex == NULL) {
        s_snap_mutex = xSemaphoreCreateMutex();
        if (s_snap_mutex == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    BaseType_t res = xTaskCreatePinnedToCore(
        stm32_worker_task,
        "stm32_uart_c1",
        4096,
        NULL,
        5,
        NULL,
        1 /* Core 1 */
    );
    if (res != pdPASS) {
        return ESP_FAIL;
    }

    return ESP_OK;
}

void stm32_worker_set_telemetry_cb(stm32_worker_telemetry_cb_t cb)
{
    if (s_snap_mutex != NULL) {
        xSemaphoreTake(s_snap_mutex, portMAX_DELAY);
        s_telem_cb = cb;
        xSemaphoreGive(s_snap_mutex);
    } else {
        s_telem_cb = cb;
    }
}

bool stm32_worker_enqueue(const stm32_cmd_msg_t *msg)
{
    if (s_cmd_queue == NULL || msg == NULL) {
        return false;
    }
    return xQueueSend(s_cmd_queue, msg, pdMS_TO_TICKS(50)) == pdTRUE;
}

void stm32_worker_get_snapshot(stm32_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    if (s_snap_mutex != NULL) {
        xSemaphoreTake(s_snap_mutex, portMAX_DELAY);
        *out = s_snapshot;
        xSemaphoreGive(s_snap_mutex);
    } else {
        memset(out, 0, sizeof(*out));
    }
}

void stm32_worker_invalidate_version(void)
{
    if (s_snap_mutex != NULL) {
        xSemaphoreTake(s_snap_mutex, portMAX_DELAY);
        s_ver_valid = false;
        s_snapshot.online = false;
        xSemaphoreGive(s_snap_mutex);
    } else {
        s_ver_valid = false;
    }
}
