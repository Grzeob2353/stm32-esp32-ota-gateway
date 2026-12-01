#include "dns_server.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include <stdint.h>
#include <string.h>

static const char *TAG = "dns_captive";

#define DNS_PORT       53
#define DNS_MAX_PKT    512

static void dns_server_task(void *arg)
{
    (void)arg;
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "Failed to create UDP socket");
        vTaskDelete(NULL);
        return;
    }

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(DNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "Failed to bind port %d", DNS_PORT);
        close(sock);
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "Captive Portal DNS server listening on UDP/%d (Core %d)",
             DNS_PORT, xPortGetCoreID());

    uint8_t rx[DNS_MAX_PKT];
    uint8_t tx[DNS_MAX_PKT];

    for (;;) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int len = recvfrom(sock, rx, sizeof(rx), 0,
                           (struct sockaddr *)&client_addr, &client_len);
        if (len < 12) {
            continue;
        }

        /* Locate end of QNAME safely */
        int q_end = 12;
        while (q_end < len && rx[q_end] != 0) {
            uint8_t label_len = rx[q_end];
            if ((label_len & 0xC0U) != 0U) {
                q_end += 2;
                break;
            }
            q_end += 1 + label_len;
        }
        if (q_end >= len) {
            continue;
        }
        if (rx[q_end] == 0) {
            q_end++;
        }
        if (q_end + 4 > len) {
            continue;
        }

        uint16_t qtype = (uint16_t)(((uint16_t)rx[q_end] << 8) | rx[q_end + 1]);
        int question_end = q_end + 4;
        if (question_end + 16 > (int)sizeof(tx)) {
            continue;
        }

        memcpy(tx, rx, (size_t)question_end);
        tx[2] = 0x81U; /* QR=1 (response), RD=1 */
        tx[3] = 0x80U; /* RA=1, RCODE=0 */
        tx[4] = 0x00U;
        tx[5] = 0x01U; /* QDCOUNT=1 */
        tx[8] = 0x00U;
        tx[9] = 0x00U; /* NSCOUNT=0 */
        tx[10] = 0x00U;
        tx[11] = 0x00U; /* ARCOUNT=0 */

        int tx_len = question_end;
        if (qtype == 1U || qtype == 255U) { /* A or ANY -> 192.168.4.1 */
            tx[6] = 0x00U;
            tx[7] = 0x01U; /* ANCOUNT=1 */

            static const uint8_t answer_rec[16] = {
                0xC0, 0x0C,             /* Name pointer to offset 12 */
                0x00, 0x01,             /* Type A */
                0x00, 0x01,             /* Class IN */
                0x00, 0x00, 0x00, 0x3C, /* TTL 60 s */
                0x00, 0x04,             /* RDLENGTH 4 */
                192, 168, 4, 1          /* SoftAP IP */
            };
            memcpy(tx + tx_len, answer_rec, sizeof(answer_rec));
            tx_len += (int)sizeof(answer_rec);
        } else {
            tx[6] = 0x00U;
            tx[7] = 0x00U; /* ANCOUNT=0 for AAAA/HTTPS/etc. */
        }

        sendto(sock, tx, (size_t)tx_len, 0,
               (struct sockaddr *)&client_addr, client_len);
    }
}

esp_err_t dns_server_start(void)
{
    BaseType_t res = xTaskCreatePinnedToCore(
        dns_server_task,
        "dns_captive_c0",
        3072,
        NULL,
        4,
        NULL,
        0 /* Core 0 */
    );
    return (res == pdPASS) ? ESP_OK : ESP_FAIL;
}
