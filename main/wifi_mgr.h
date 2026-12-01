#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_netif.h"
#include "esp_wifi_types.h"

typedef struct {
    bool sta_configured;
    bool sta_connected;
    char ssid[33];
    int8_t rssi;
    uint8_t channel;
    char ip[16];
    char netmask[16];
    char gateway[16];
    char dns[16];
    char mac[18];
    uint32_t connected_s;       /* seconds connected */
    uint8_t last_reason;        /* last disconnect reason (wifi_err_reason_t) */
    bool ap_active;
    bool ap_open;
    char ap_ssid[33];
    char ap_ip[16];
    int ap_clients;
} wifi_status_t;

/** Called from the WiFi manager task when the station gets or loses its IP. */
typedef void (*wifi_ip_cb_t)(bool up);

void wifi_mgr_init(wifi_ip_cb_t cb);
void wifi_mgr_get_status(wifi_status_t *st);
bool wifi_mgr_sta_connected(void);
/** Station IP/netmask/gateway; false if not connected. */
bool wifi_mgr_get_sta_ip(esp_netif_ip_info_t *info);
esp_netif_t *wifi_mgr_sta_netif(void);
bool wifi_mgr_ap_active(void);
/** Re-read WiFi settings from g_settings and reconnect. */
void wifi_mgr_reconnect(void);
/** Start the access point for `seconds` (it also stays up while clients are connected). */
void wifi_mgr_start_recovery_ap(uint32_t seconds);
/** Blocking scan (~3 s). Returns the number of records written, or -1. */
int wifi_mgr_scan(wifi_ap_record_t *out, int max);
/** Update DHCP / mDNS hostname. */
void wifi_mgr_set_hostname(const char *hostname);
