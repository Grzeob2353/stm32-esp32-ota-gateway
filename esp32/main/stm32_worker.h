#ifndef ESP32_STM32_WORKER_H
#define ESP32_STM32_WORKER_H

#include "esp_err.h"
#include "uart_link.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    STM32_CMD_TOGGLE_LED = 0,
    STM32_CMD_SET_ACTUATORS
} stm32_cmd_type_t;

typedef struct {
    stm32_cmd_type_t type;
    uint8_t          value;
} stm32_cmd_msg_t;

typedef struct {
    bool              online;
    uint8_t           ver_maj;
    uint8_t           ver_min;
    uint8_t           ver_pat;
    stm32_telemetry_t telem;
    uint32_t          tx_ok_count;
    uint32_t          tx_err_count;
} stm32_snapshot_t;

typedef void (*stm32_worker_telemetry_cb_t)(const stm32_snapshot_t *snap);

esp_err_t stm32_worker_start(void);
void      stm32_worker_set_telemetry_cb(stm32_worker_telemetry_cb_t cb);
bool      stm32_worker_enqueue(const stm32_cmd_msg_t *msg);
void      stm32_worker_get_snapshot(stm32_snapshot_t *out);
void      stm32_worker_invalidate_version(void);

#endif /* ESP32_STM32_WORKER_H */
