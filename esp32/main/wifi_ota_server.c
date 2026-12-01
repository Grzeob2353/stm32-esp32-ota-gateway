#include "wifi_ota_server.h"
#include "dns_server.h"
#include "stm32_ota.h"
#include "stm32_worker.h"
#include "uart_link.h"

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs_flash.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "wifi_ota";

#define MAX_WS_CLIENTS 4

static httpd_handle_t    s_server = NULL;
static SemaphoreHandle_t s_ws_mutex = NULL;
static int               s_ws_fds[MAX_WS_CLIENTS] = { -1, -1, -1, -1 };

static const char INDEX_HTML[] =
"<!DOCTYPE html><html><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>STM32 + ESP32 IoT Gateway</title>"
"<style>"
"body{font-family:system-ui,sans-serif;max-width:620px;margin:20px auto;padding:0 14px;background:#0f172a;color:#e2e8f0}"
".hdr{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:8px}"
".badge{font-size:12px;padding:4px 10px;border-radius:999px;background:#1e293b;border:1px solid #334155}"
".badge.live{background:#064e3b;border-color:#10b981;color:#a7f3d0}"
".card{background:#1e293b;border-radius:10px;padding:16px;margin:12px 0;border:1px solid #334155}"
".grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px;margin:10px 0}"
".tile{background:#0f172a;padding:10px;border-radius:8px;border:1px solid #334155}"
".lbl{font-size:11px;color:#94a3b8;text-transform:uppercase}"
".val{font-size:18px;font-weight:700;margin-top:2px}"
".bar{height:6px;background:#334155;border-radius:4px;overflow:hidden;margin-top:6px}"
".bar>i{display:block;height:100%;background:#38bdf8;width:0%;transition:width .2s}"
"button{background:#3b82f6;color:#fff;border:0;padding:8px 13px;border-radius:6px;cursor:pointer;font-weight:600;margin:3px}"
"button.on{background:#16a34a}button:disabled{opacity:.5;cursor:not-allowed}"
"input[type=file]{display:block;margin:10px 0 12px;color:#cbd5e1}"
"pre{background:#020617;padding:10px;border-radius:6px;overflow:auto;font-size:12px;max-height:110px}"
"</style></head><body>"
"<div class='hdr'><h2>STM32 + ESP32 Gateway</h2>"
"<span id='wsb' class='badge'>Connecting...</span></div>"
"<div class='card'>"
"<div id='st' style='font-size:13px;color:#cbd5e1'>Waiting for Core 1 snapshot...</div>"
"<div class='grid'>"
"<div class='tile'><div class='lbl'>Distance (HC-SR04)</div><div id='dist' class='val'>N/A</div>"
"<div class='bar'><i id='dbar'></i></div></div>"
"<div class='tile'><div class='lbl'>RFID Card UID</div><div id='rfid' class='val'>none</div></div>"
"<div class='tile'><div class='lbl'>Sound (KY-037)</div><div id='snd' class='val'>Quiet</div></div>"
"<div class='tile'><div class='lbl'>Button (74LS14)</div><div id='btnst' class='val'>Released</div></div>"
"</div>"
"<button onclick='wsCmd({cmd:\"led\"})'>Toggle PC13 LED</button>"
"<span id='stats' style='font-size:12px;color:#94a3b8;margin-left:8px'></span>"
"</div>"
"<div class='card'><h3>Actuators</h3>"
"<button id='b0' onclick='togAct(1)'>Relay</button>"
"<button id='b1' onclick='togAct(2)'>RGB R</button>"
"<button id='b2' onclick='togAct(4)'>RGB G</button>"
"<button id='b3' onclick='togAct(8)'>RGB B</button>"
"<button id='b4' onclick='togAct(16)'>Buzzer</button>"
"</div>"
"<div class='card'><h3>STM32 AN3155 Wi-Fi OTA (.bin)</h3>"
"<input id='fw' type='file' accept='.bin'>"
"<button id='obtn' onclick='upload()'>Upload &amp; Flash</button>"
"<pre id='log'>Ready (Core 0: Wi-Fi/WS/OTA | Core 1: UART2).</pre>"
"</div>"
"<script>"
"let actMask=0,ws=null,rfidHist=[],lastWsMsg=0;"
"function renderAct(){[1,2,4,8,16].forEach((m,i)=>document.getElementById('b'+i).className=(actMask&m)?'on':'');}"
"function applySnap(d){"
" document.getElementById('st').innerText=d.online?"
"  `STM32 Online | ${d.version} | Uptime: ${d.uptime_ms} ms`:'STM32 Offline / OTA busy';"
" const distEl=document.getElementById('dist'),dbar=document.getElementById('dbar');"
" if(d.distance_mm===65535||!d.online){distEl.innerText='N/A';dbar.style.width='0%';}"
" else{distEl.innerText=d.distance_mm+' mm';dbar.style.width=Math.min(100,Math.round(d.distance_mm/20))+'%';}"
" document.getElementById('rfid').innerText=d.rfid;"
" if(d.rfid!=='none'&&rfidHist[0]!==d.rfid){rfidHist.unshift(d.rfid);rfidHist=rfidHist.slice(0,5);"
"  document.getElementById('log').innerText='RFID seen: '+rfidHist.join(', ');}"
" document.getElementById('snd').innerText=d.sound?'DETECTED':'Quiet';"
" document.getElementById('btnst').innerText=d.button?'PRESSED':'Released';"
" document.getElementById('stats').innerText=`UART OK:${d.tx_ok} ERR:${d.tx_err}`;"
" actMask=d.actuators&31;renderAct();"
"}"
"function wsCmd(obj){if(ws&&ws.readyState===1)ws.send(JSON.stringify(obj));"
" else if(obj.cmd==='led')fetch('/api/led',{method:'POST'});"
" else fetch('/api/actuators?mask='+obj.mask,{method:'POST'});}"
"function togAct(bit){actMask^=bit;renderAct();wsCmd({cmd:'actuators',mask:actMask});}"
"async function pollOnce(){try{const r=await fetch('/api/telemetry');applySnap(await r.json());}catch(_){}}"
"function connectWs(){"
" const b=document.getElementById('wsb');"
" ws=new WebSocket('ws://'+location.host+'/ws');"
" ws.onopen=()=>{b.className='badge live';b.innerText='WS Live (Dual-Core)';};"
" ws.onmessage=e=>{lastWsMsg=Date.now();try{applySnap(JSON.parse(e.data));}catch(_){}};"
" ws.onclose=()=>{b.className='badge';b.innerText='HTTP Live';setTimeout(connectWs,1500);};"
"}"
"async function upload(){"
" const f=document.getElementById('fw').files[0],log=document.getElementById('log'),btn=document.getElementById('obtn');"
" if(!f){log.innerText='Select a .bin file first.';return;}"
" btn.disabled=true;log.innerText=`Uploading ${f.name} (${f.size} B)...`;"
" try{const r=await fetch('/ota',{method:'POST',body:f});log.innerText=await r.text();}"
" catch(e){log.innerText='Error: '+e;}"
" btn.disabled=false;"
"}"
"pollOnce();connectWs();setInterval(()=>{if(Date.now()-lastWsMsg>1500)pollOnce();},500);"
"</script></body></html>";

static void ws_add_fd(int fd)
{
    if (s_ws_mutex == NULL || fd < 0) {
        return;
    }
    xSemaphoreTake(s_ws_mutex, portMAX_DELAY);
    for (int i = 0; i < MAX_WS_CLIENTS; ++i) {
        if (s_ws_fds[i] == fd) {
            xSemaphoreGive(s_ws_mutex);
            return;
        }
    }
    for (int i = 0; i < MAX_WS_CLIENTS; ++i) {
        if (s_ws_fds[i] < 0) {
            s_ws_fds[i] = fd;
            break;
        }
    }
    xSemaphoreGive(s_ws_mutex);
}

static void ws_remove_fd(int fd)
{
    if (s_ws_mutex == NULL || fd < 0) {
        return;
    }
    xSemaphoreTake(s_ws_mutex, portMAX_DELAY);
    for (int i = 0; i < MAX_WS_CLIENTS; ++i) {
        if (s_ws_fds[i] == fd) {
            s_ws_fds[i] = -1;
        }
    }
    xSemaphoreGive(s_ws_mutex);
}

static bool ws_has_clients(void)
{
    if (s_ws_mutex == NULL) {
        return false;
    }
    bool any = false;
    xSemaphoreTake(s_ws_mutex, portMAX_DELAY);
    for (int i = 0; i < MAX_WS_CLIENTS; ++i) {
        if (s_ws_fds[i] >= 0) {
            any = true;
            break;
        }
    }
    xSemaphoreGive(s_ws_mutex);
    return any;
}

static void format_snapshot_json(const stm32_snapshot_t *snap, char *buf, size_t cap)
{
    char rfid_str[16] = "none";
    uint8_t rc522_ver = 0U;
    uint8_t echo_irqs = 0U;
    if (snap->telem.rfid_uid_len == 4U) {
        snprintf(rfid_str, sizeof(rfid_str), "%02X%02X%02X%02X",
                 snap->telem.rfid_uid[0], snap->telem.rfid_uid[1],
                 snap->telem.rfid_uid[2], snap->telem.rfid_uid[3]);
    } else {
        rc522_ver = snap->telem.rfid_uid[0];
        echo_irqs = snap->telem.rfid_uid[1];
    }
    snprintf(buf, cap,
             "{\"ok\":%s,\"online\":%s,\"version\":\"v%u.%u.%u\",\"uptime_ms\":%lu,"
             "\"distance_mm\":%u,\"sound\":%u,\"button\":%u,\"rfid\":\"%s\","
             "\"rc522_ver\":%u,\"echo_irqs\":%u,"
             "\"actuators\":%u,\"tx_ok\":%lu,\"tx_err\":%lu}",
             snap->online ? "true" : "false",
             snap->online ? "true" : "false",
             snap->ver_maj, snap->ver_min, snap->ver_pat,
             (unsigned long)snap->telem.uptime_ms,
             (unsigned)snap->telem.distance_mm,
             snap->telem.sound_detected ? 1U : 0U,
             snap->telem.button_pressed ? 1U : 0U,
             rfid_str,
             (unsigned)rc522_ver,
             (unsigned)echo_irqs,
             (unsigned)snap->telem.actuators_mask,
             (unsigned long)snap->tx_ok_count,
             (unsigned long)snap->tx_err_count);
}

static void ws_broadcast_work(void *arg)
{
    char *json = (char *)arg;
    if (json == NULL) {
        return;
    }
    if (s_server == NULL || s_ws_mutex == NULL) {
        free(json);
        return;
    }

    int fds[MAX_WS_CLIENTS];
    xSemaphoreTake(s_ws_mutex, portMAX_DELAY);
    memcpy(fds, s_ws_fds, sizeof(fds));
    xSemaphoreGive(s_ws_mutex);

    httpd_ws_frame_t ws_pkt = {
        .final = true,
        .fragmented = false,
        .type = HTTPD_WS_TYPE_TEXT,
        .payload = (uint8_t *)json,
        .len = strlen(json),
    };

    for (int i = 0; i < MAX_WS_CLIENTS; ++i) {
        if (fds[i] < 0) {
            continue;
        }
        httpd_ws_client_info_t info = httpd_ws_get_fd_info(s_server, fds[i]);
        if (info == HTTPD_WS_CLIENT_INVALID) {
            ws_remove_fd(fds[i]);
        } else if (info == HTTPD_WS_CLIENT_WEBSOCKET) {
            if (httpd_ws_send_frame_async(s_server, fds[i], &ws_pkt) != ESP_OK) {
                ws_remove_fd(fds[i]);
            }
        }
    }

    free(json);
}

void wifi_ota_broadcast_telemetry(const stm32_snapshot_t *snap)
{
    if (snap == NULL || s_server == NULL || !ws_has_clients()) {
        return;
    }
    char *json = malloc(320);
    if (json == NULL) {
        return;
    }
    format_snapshot_json(snap, json, 320);
    if (httpd_queue_work(s_server, ws_broadcast_work, json) != ESP_OK) {
        free(json);
    }
}

static esp_err_t handle_ws(httpd_req_t *req)
{
    if (req->method == HTTP_GET) {
        int fd = httpd_req_to_sockfd(req);
        ws_add_fd(fd);
        ESP_LOGI(TAG, "WebSocket client connected (fd=%d)", fd);
        return ESP_OK;
    }

    httpd_ws_frame_t ws_pkt;
    memset(&ws_pkt, 0, sizeof(ws_pkt));
    ws_pkt.type = HTTPD_WS_TYPE_TEXT;

    esp_err_t err = httpd_ws_recv_frame(req, &ws_pkt, 0);
    if (err != ESP_OK) {
        return err;
    }

    if (ws_pkt.len == 0 || ws_pkt.len > 128) {
        return ESP_OK;
    }

    char buf[129] = {0};
    ws_pkt.payload = (uint8_t *)buf;
    err = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
    if (err != ESP_OK) {
        return err;
    }

    if (ws_pkt.type == HTTPD_WS_TYPE_CLOSE) {
        ws_remove_fd(httpd_req_to_sockfd(req));
        return ESP_OK;
    }

    if (ws_pkt.type == HTTPD_WS_TYPE_TEXT) {
        if (strstr(buf, "\"led\"") != NULL) {
            stm32_cmd_msg_t msg = { .type = STM32_CMD_TOGGLE_LED, .value = 0 };
            stm32_worker_enqueue(&msg);
        } else if (strstr(buf, "\"actuators\"") != NULL) {
            char *p = strstr(buf, "\"mask\"");
            if (p != NULL) {
                p = strchr(p, ':');
                if (p != NULL) {
                    stm32_cmd_msg_t msg = {
                        .type = STM32_CMD_SET_ACTUATORS,
                        .value = (uint8_t)strtoul(p + 1, NULL, 0),
                    };
                    stm32_worker_enqueue(&msg);
                }
            }
        }
    }

    return ESP_OK;
}

static esp_err_t handle_root_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_status_get(httpd_req_t *req)
{
    char json[160];
    stm32_snapshot_t snap;
    stm32_worker_get_snapshot(&snap);

    if (snap.online) {
        snprintf(json, sizeof(json),
                 "{\"ok\":true,\"version\":\"v%u.%u.%u\",\"uptime_ms\":%lu}",
                 snap.ver_maj, snap.ver_min, snap.ver_pat,
                 (unsigned long)snap.telem.uptime_ms);
    } else {
        snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"offline\"}");
    }

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_telemetry_get(httpd_req_t *req)
{
    char json[320];
    stm32_snapshot_t snap;
    stm32_worker_get_snapshot(&snap);
    format_snapshot_json(&snap, json, sizeof(json));

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_led_post(httpd_req_t *req)
{
    stm32_cmd_msg_t msg = { .type = STM32_CMD_TOGGLE_LED, .value = 0 };
    bool queued = stm32_worker_enqueue(&msg);

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req,
                           queued ? "{\"ok\":true,\"queued\":true}" : "{\"ok\":false,\"error\":\"queue_full\"}",
                           HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_actuators_post(httpd_req_t *req)
{
    char json[128];
    uint8_t mask = 0U;
    bool has_mask = false;

    char query[64];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        char val[16];
        if (httpd_query_key_value(query, "mask", val, sizeof(val)) == ESP_OK) {
            mask = (uint8_t)strtoul(val, NULL, 0);
            has_mask = true;
        }
    }

    if (!has_mask && req->content_len > 0 && req->content_len < 64) {
        char body[64] = {0};
        int got = httpd_req_recv(req, body, (size_t)req->content_len);
        if (got > 0) {
            char *p = strstr(body, "mask");
            if (p != NULL) {
                p = strchr(p, ':');
                if (p != NULL) {
                    mask = (uint8_t)strtoul(p + 1, NULL, 0);
                    has_mask = true;
                }
            } else if (got == 1) {
                mask = (uint8_t)body[0];
                has_mask = true;
            }
        }
    }

    if (!has_mask) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_send(req, "{\"ok\":false,\"error\":\"missing mask\"}",
                               HTTPD_RESP_USE_STRLEN);
    }

    stm32_cmd_msg_t msg = { .type = STM32_CMD_SET_ACTUATORS, .value = mask };
    bool queued = stm32_worker_enqueue(&msg);
    snprintf(json, sizeof(json), "{\"ok\":%s,\"queued\":true,\"actuators\":%u}",
             queued ? "true" : "false", (unsigned)(mask & 31U));

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_ota_post(httpd_req_t *req)
{
    char resp[192];
    if (req->content_len <= 0 || req->content_len > (int)STM32_FLASH_MAX_SIZE) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_set_type(req, "application/json");
        snprintf(resp, sizeof(resp),
                 "{\"status\":\"error\",\"reason\":\"invalid content_len %d\"}",
                 req->content_len);
        return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
    }

    uint32_t total = (uint32_t)req->content_len;
    ESP_LOGI(TAG, "Starting STM32 OTA HTTP upload (%lu bytes) on Core %d",
             (unsigned long)total, xPortGetCoreID());

    stm32_ota_ctx_t ctx;
    esp_err_t err = stm32_ota_begin(&ctx, total);
    if (err != ESP_OK) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_set_type(req, "application/json");
        snprintf(resp, sizeof(resp),
                 "{\"status\":\"error\",\"stage\":\"begin\",\"err\":\"%s\"}",
                 esp_err_to_name(err));
        return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
    }

    uint8_t *rx_buf = malloc(1024);
    if (rx_buf == NULL) {
        stm32_ota_abort(&ctx);
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_send(req, "{\"status\":\"error\",\"stage\":\"alloc\"}",
                               HTTPD_RESP_USE_STRLEN);
    }

    uint32_t remaining = total;
    while (remaining > 0) {
        size_t to_read = remaining > 1024U ? 1024U : remaining;
        int got = httpd_req_recv(req, (char *)rx_buf, to_read);
        if (got <= 0) {
            if (got == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            free(rx_buf);
            stm32_ota_abort(&ctx);
            httpd_resp_set_status(req, "500 Internal Server Error");
            httpd_resp_set_type(req, "application/json");
            return httpd_resp_send(req, "{\"status\":\"error\",\"stage\":\"recv\"}",
                                   HTTPD_RESP_USE_STRLEN);
        }

        err = stm32_ota_write(&ctx, rx_buf, (size_t)got);
        if (err != ESP_OK) {
            free(rx_buf);
            stm32_ota_abort(&ctx);
            httpd_resp_set_status(req, "500 Internal Server Error");
            httpd_resp_set_type(req, "application/json");
            snprintf(resp, sizeof(resp),
                     "{\"status\":\"error\",\"stage\":\"write\",\"err\":\"%s\"}",
                     esp_err_to_name(err));
            return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
        }
        remaining -= (uint32_t)got;
    }
    free(rx_buf);

    err = stm32_ota_finish(&ctx, true);
    if (err != ESP_OK) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_set_type(req, "application/json");
        snprintf(resp, sizeof(resp),
                 "{\"status\":\"error\",\"stage\":\"finish\",\"err\":\"%s\"}",
                 esp_err_to_name(err));
        return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
    }

    stm32_worker_invalidate_version();

    uint8_t maj = 0, min = 0, pat = 0;
    char ver_str[24] = "unknown";
    if (stm32_link_lock(500)) {
        if (stm32_link_get_version(&maj, &min, &pat) == ESP_OK) {
            snprintf(ver_str, sizeof(ver_str), "v%u.%u.%u", maj, min, pat);
        }
        stm32_link_unlock();
    }

    ESP_LOGI(TAG, "STM32 OTA succeeded! New version: %s (%lu bytes)",
             ver_str, (unsigned long)total);

    httpd_resp_set_type(req, "application/json");
    snprintf(resp, sizeof(resp),
             "{\"status\":\"ok\",\"bytes\":%lu,\"pid\":\"0x%04X\",\"version\":\"%s\"}",
             (unsigned long)total, ctx.chip_pid, ver_str);
    return httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_captive_404(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, "Redirecting to STM32 Gateway...", HTTPD_RESP_USE_STRLEN);
}

static void wifi_event_handler(void *arg,
                               esp_event_base_t event_base,
                               int32_t event_id,
                               void *event_data)
{
    (void)arg;
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "Wi-Fi STA disconnected, retrying...");
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Wi-Fi STA connected! IP: " IPSTR, IP2STR(&event->ip_info.ip));
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *ev = (wifi_event_ap_staconnected_t *)event_data;
        ESP_LOGI(TAG, "SoftAP client connected: " MACSTR, MAC2STR(ev->mac));
    }
}

static esp_err_t init_wifi(bool *out_is_ap)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    if (strlen(CONFIG_GATEWAY_WIFI_SSID) > 0) {
        *out_is_ap = false;
        esp_netif_create_default_wifi_sta();
        wifi_config_t sta_cfg = {0};
        strncpy((char *)sta_cfg.sta.ssid, CONFIG_GATEWAY_WIFI_SSID,
                sizeof(sta_cfg.sta.ssid) - 1);
        strncpy((char *)sta_cfg.sta.password, CONFIG_GATEWAY_WIFI_PASS,
                sizeof(sta_cfg.sta.password) - 1);

        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
        ESP_ERROR_CHECK(esp_wifi_start());
        ESP_LOGI(TAG, "Wi-Fi STA starting (SSID=%s)", CONFIG_GATEWAY_WIFI_SSID);
    } else {
        *out_is_ap = true;
        esp_netif_create_default_wifi_ap();
        wifi_config_t ap_cfg = {
            .ap = {
                .channel = 1,
                .max_connection = 4,
                .authmode = WIFI_AUTH_WPA2_PSK,
            },
        };
        strncpy((char *)ap_cfg.ap.ssid, CONFIG_GATEWAY_AP_SSID,
                sizeof(ap_cfg.ap.ssid) - 1);
        ap_cfg.ap.ssid_len = (uint8_t)strlen((const char *)ap_cfg.ap.ssid);
        strncpy((char *)ap_cfg.ap.password, CONFIG_GATEWAY_AP_PASS,
                sizeof(ap_cfg.ap.password) - 1);
        if (strlen(CONFIG_GATEWAY_AP_PASS) == 0) {
            ap_cfg.ap.authmode = WIFI_AUTH_OPEN;
        }

        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));
        ESP_ERROR_CHECK(esp_wifi_start());
        ESP_LOGI(TAG, "Wi-Fi SoftAP started! SSID='%s' PASS='%s' IP=192.168.4.1",
                 CONFIG_GATEWAY_AP_SSID, CONFIG_GATEWAY_AP_PASS);
    }

    return ESP_OK;
}

static esp_err_t start_http_server(bool is_ap)
{
    if (s_ws_mutex == NULL) {
        s_ws_mutex = xSemaphoreCreateMutex();
        if (s_ws_mutex == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.core_id = 0; /* Pin HTTP/WebSocket server to Core 0 */
    config.stack_size = 6144;
    config.recv_wait_timeout = 10;
    config.send_wait_timeout = 10;

    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        return err;
    }

    const httpd_uri_t root_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = handle_root_get,
    };
    const httpd_uri_t ws_uri = {
        .uri = "/ws",
        .method = HTTP_GET,
        .handler = handle_ws,
        .is_websocket = true,
    };
    const httpd_uri_t status_uri = {
        .uri = "/api/status",
        .method = HTTP_GET,
        .handler = handle_status_get,
    };
    const httpd_uri_t telemetry_uri = {
        .uri = "/api/telemetry",
        .method = HTTP_GET,
        .handler = handle_telemetry_get,
    };
    const httpd_uri_t led_uri = {
        .uri = "/api/led",
        .method = HTTP_POST,
        .handler = handle_led_post,
    };
    const httpd_uri_t actuators_uri = {
        .uri = "/api/actuators",
        .method = HTTP_POST,
        .handler = handle_actuators_post,
    };
    const httpd_uri_t ota_uri = {
        .uri = "/ota",
        .method = HTTP_POST,
        .handler = handle_ota_post,
    };

    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &root_uri));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &ws_uri));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &status_uri));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &telemetry_uri));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &led_uri));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &actuators_uri));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &ota_uri));

    if (is_ap) {
        ESP_ERROR_CHECK(httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, handle_captive_404));
    }

    ESP_LOGI(TAG, "HTTP + WebSocket server listening on port %d (Core 0)", config.server_port);
    return ESP_OK;
}

esp_err_t wifi_ota_server_start(void)
{
    bool is_ap = true;
    ESP_ERROR_CHECK(init_wifi(&is_ap));
    if (is_ap) {
        ESP_ERROR_CHECK(dns_server_start());
    }
    return start_http_server(is_ap);
}
