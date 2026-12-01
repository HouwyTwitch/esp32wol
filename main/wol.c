#include "wol.h"

#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "netutil.h"
#include "status_led.h"
#include "wifi_mgr.h"

static const char *TAG = "wol";

static void set_err(char *err, size_t len, const char *msg)
{
    if (err && len) strlcpy(err, msg, len);
}

esp_err_t wol_send(const uint8_t mac[6], const char *target, uint16_t port,
                   const uint8_t *secureon, char *err, size_t err_len)
{
    if (!mac_is_valid_unicast(mac)) {
        set_err(err, err_len, "Некорректный MAC-адрес");
        return ESP_ERR_INVALID_ARG;
    }
    if (port == 0) port = 9;

    uint8_t pkt[6 + 16 * 6 + 6];
    memset(pkt, 0xFF, 6);
    for (int i = 0; i < 16; i++) memcpy(pkt + 6 + i * 6, mac, 6);
    size_t len = 6 + 16 * 6;
    if (secureon) {
        memcpy(pkt + len, secureon, 6);
        len += 6;
    }

    uint32_t dests[2];
    int ndest = 0;
    if (target && target[0]) {
        if (!ip_resolve(target, &dests[0])) {
            set_err(err, err_len, "Не удалось определить адрес назначения");
            return ESP_ERR_NOT_FOUND;
        }
        ndest = 1;
    } else {
        dests[ndest++] = htonl(INADDR_BROADCAST);
        esp_netif_ip_info_t info;
        if (wifi_mgr_get_sta_ip(&info)) {
            uint32_t bcast = (info.ip.addr & info.netmask.addr) | ~info.netmask.addr;
            if (bcast != htonl(INADDR_BROADCAST)) dests[ndest++] = bcast;
        }
    }
    if (!wifi_mgr_sta_connected() && !(target && target[0])) {
        set_err(err, err_len, "Нет подключения к WiFi");
        return ESP_ERR_INVALID_STATE;
    }

    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) {
        set_err(err, err_len, "Не удалось создать сокет");
        return ESP_FAIL;
    }
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));

    int sent = 0;
    for (int round = 0; round < 3; round++) {
        for (int d = 0; d < ndest; d++) {
            struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = dests[d] };
            if (sendto(s, pkt, len, 0, (struct sockaddr *)&to, sizeof(to)) == (int)len) sent++;
        }
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    close(s);

    char macs[18];
    mac_format(mac, macs);
    if (!sent) {
        ESP_LOGE(TAG, "Magic packet to %s failed", macs);
        set_err(err, err_len, "Пакет не отправлен (ошибка сети)");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "Magic packet for %s sent (%d datagrams, port %u)", macs, sent, port);
    status_led_flash(255, 255, 255, 3);
    return ESP_OK;
}
