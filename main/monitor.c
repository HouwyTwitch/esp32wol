#include "monitor.h"

#include <stdlib.h>
#include <string.h>
#include "devices.h"
#include "esp_heap_caps.h"
#include "event_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "netutil.h"
#include "scanner.h"
#include "wifi_mgr.h"

#define UI_ACTIVE_S     120
#define PERIOD_UI_S     15
#define PERIOD_IDLE_S   60
#define PERIOD_FAST_S   4

static volatile uint32_t s_ui_seen;

struct mac_ctx {
    const uint8_t *mac;
    uint32_t ip;
};

static void arp_mac_cb(uint32_t ip, const uint8_t mac[6], void *ctx)
{
    struct mac_ctx *m = ctx;
    if (memcmp(mac, m->mac, 6) == 0) m->ip = ip;
}

static bool device_address(const device_t *d, uint32_t *ip)
{
    if (d->ip[0] && ip_parse(d->ip, ip)) return true;
    struct mac_ctx m = { .mac = d->mac };
    net_arp_foreach(arp_mac_cb, &m);
    if (m.ip) { *ip = m.ip; return true; }
    return scanner_lookup_mac(d->mac, ip);
}

static void monitor_task(void *arg)
{
    (void)arg;
    /* Working copies live in PSRAM when there is some */
    device_t *devs = heap_caps_calloc(CONFIG_WOL_MAX_DEVICES, sizeof(device_t), MALLOC_CAP_SPIRAM);
    device_status_t *st = heap_caps_calloc(CONFIG_WOL_MAX_DEVICES, sizeof(device_status_t), MALLOC_CAP_SPIRAM);
    if (!devs) devs = calloc(CONFIG_WOL_MAX_DEVICES, sizeof(device_t));
    if (!st) st = calloc(CONFIG_WOL_MAX_DEVICES, sizeof(device_status_t));
    static uint32_t tried[CONFIG_WOL_MAX_DEVICES];   /* by index; reset when the list changes */
    static uint16_t tried_id[CONFIG_WOL_MAX_DEVICES];
    if (!devs || !st) {
        vTaskDelete(NULL);
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(5000));
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (!wifi_mgr_sta_connected() || scanner_running()) continue;

        uint32_t now = uptime_s();
        bool ui = now - s_ui_seen < UI_ACTIVE_S;
        int n = devices_snapshot(devs, st, CONFIG_WOL_MAX_DEVICES);
        for (int i = 0; i < n; i++) {
            if (tried_id[i] != devs[i].id) { tried_id[i] = devs[i].id; tried[i] = 0; }
            uint32_t period = st[i].fast_until > now ? PERIOD_FAST_S : (ui ? PERIOD_UI_S : PERIOD_IDLE_S);
            uint32_t last = st[i].last_check > tried[i] ? st[i].last_check : tried[i];
            if (last != 0 && now - last < period) continue;

            tried[i] = now;
            uint32_t ip;
            if (!device_address(&devs[i], &ip)) continue;   /* address unknown yet */
            uint32_t rtt = 0;
            bool alive = net_host_alive(ip, &rtt);
            char ips[16];
            ip_format(ip, ips);
            devices_set_status(devs[i].id, alive, rtt, ips);
            break;   /* one probe per second keeps the network quiet */
        }
    }
}

void monitor_init(void)
{
    xTaskCreate(monitor_task, "monitor", 4096, NULL, 2, NULL);
}

void monitor_touch(void)
{
    s_ui_seen = uptime_s();
}
