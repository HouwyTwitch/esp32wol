#include "dns_server.h"

#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

static const char *TAG = "dns";
static volatile bool s_run;
static TaskHandle_t s_task;

#define AP_IP_BYTES 192, 168, 4, 1

static void dns_task(void *arg)
{
    (void)arg;
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket failed");
        goto out;
    }
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY) };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind failed");
        close(sock);
        goto out;
    }
    struct timeval tv = { .tv_sec = 1 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    uint8_t buf[512];
    while (s_run) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        int len = recvfrom(sock, buf, sizeof(buf) - 16, 0, (struct sockaddr *)&from, &fl);
        if (len < 12) continue;
        /* Standard query with exactly one question */
        if ((buf[2] & 0x80) || (buf[2] & 0x78) || buf[4] != 0 || buf[5] != 1) continue;

        int p = 12;
        while (p < len && buf[p] != 0) p += buf[p] + 1;   /* skip QNAME */
        if (p + 5 > len) continue;
        uint16_t qtype = (buf[p + 1] << 8) | buf[p + 2];
        int qend = p + 5;

        buf[2] = 0x84 | (buf[2] & 0x01);   /* QR, AA, keep RD */
        buf[3] = 0x00;                     /* RA=0, NOERROR */
        buf[6] = 0; buf[7] = 0;            /* ANCOUNT */
        buf[8] = 0; buf[9] = 0;
        buf[10] = 0; buf[11] = 0;
        int out = qend;
        if (qtype == 1 /* A */) {
            buf[7] = 1;
            const uint8_t ans[] = { 0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4, AP_IP_BYTES };
            memcpy(buf + out, ans, sizeof(ans));
            out += sizeof(ans);
        }
        sendto(sock, buf, out, 0, (struct sockaddr *)&from, fl);
    }
    close(sock);
out:
    s_task = NULL;
    vTaskDelete(NULL);
}

void dns_server_start(void)
{
    s_run = true;          /* also keeps a task that is still exiting alive */
    if (s_task) return;
    xTaskCreate(dns_task, "dns", 3072, NULL, 4, &s_task);
}

void dns_server_stop(void)
{
    s_run = false;   /* the task exits within a second */
}
