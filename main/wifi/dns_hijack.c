// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "dns_hijack.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include <string.h>

static const char  *TAG    = "dns_hijack";
static TaskHandle_t s_task = NULL;
static int          s_sock = -1;

#define DNS_PORT 53
#define BUF_SIZE 512

static void dns_task(void *arg)
{
    s_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_sock < 0) {
        ESP_LOGE(TAG, "socket() mislukt");
        s_task = NULL;
        vTaskDelete(NULL);
        return;
    }

    struct sockaddr_in addr = {
        .sin_family      = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port        = htons(DNS_PORT),
    };
    if (bind(s_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind() mislukt");
        close(s_sock);
        s_sock = -1;
        s_task = NULL;
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "DNS hijack actief op poort 53");

    static uint8_t buf[BUF_SIZE];
    static uint8_t resp[BUF_SIZE];
    struct sockaddr_in client;
    socklen_t clen = sizeof(client);

    while (1) {
        int len = recvfrom(s_sock, buf, sizeof(buf) - 1, 0, (struct sockaddr *)&client, &clen);
        if (len < 0) break;  // socket gesloten door dns_hijack_stop()
        if (len < 12) continue;

        memcpy(resp, buf, len);
        resp[2] = 0x81;
        resp[3] = 0x80;
        resp[6] = 0x00; resp[7] = 0x01;
        resp[8] = 0x00; resp[9] = 0x00;
        resp[10] = 0x00; resp[11] = 0x00;

        int rlen = len;
        resp[rlen++] = 0xC0; resp[rlen++] = 0x0C;
        resp[rlen++] = 0x00; resp[rlen++] = 0x01;
        resp[rlen++] = 0x00; resp[rlen++] = 0x01;
        resp[rlen++] = 0x00; resp[rlen++] = 0x00;
        resp[rlen++] = 0x00; resp[rlen++] = 0x3C;
        resp[rlen++] = 0x00; resp[rlen++] = 0x04;
        resp[rlen++] = 192; resp[rlen++] = 168; resp[rlen++] = 4; resp[rlen++] = 1;

        sendto(s_sock, resp, rlen, 0, (struct sockaddr *)&client, clen);
    }

    // Nette afsluiting: socket sluiten en task verwijderen
    close(s_sock);
    s_sock = -1;
    s_task = NULL;
    vTaskDelete(NULL);
}

void dns_hijack_start(void)
{
    if (s_task) return;
    xTaskCreate(dns_task, "dns_hijack", 4096, NULL, 5, &s_task);
}

void dns_hijack_stop(void)
{
    if (s_sock >= 0) {
        // shutdown() de-blokkeert recvfrom(), waarna de task zichzelf verwijdert
        shutdown(s_sock, SHUT_RDWR);
        close(s_sock);
        s_sock = -1;
    }
    // Kleine wachttijd zodat de task zijn cleanup kan afronden
    vTaskDelay(pdMS_TO_TICKS(50));
    // Fallback: als de task er nog is, forceer verwijdering
    if (s_task) {
        vTaskDelete(s_task);
        s_task = NULL;
    }
}
