#include "wifi_mgr.h"

#include <string.h>
#include "dns_server.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_wifi.h"
#include "event_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "sdkconfig.h"
#include "settings.h"

static const char *TAG = "wifi";

static esp_netif_t *s_sta;
static esp_netif_t *s_ap;
static wifi_ip_cb_t s_ip_cb;
static SemaphoreHandle_t s_lock;

static volatile bool s_sta_connected;     /* has an IP */
static volatile bool s_ip_changed_up;     /* pending callbacks for the manager task */
static volatile bool s_ip_changed_down;
static volatile bool s_reconnect_req;
static volatile bool s_scanning;
static volatile uint8_t s_last_reason;
static uint32_t s_connected_at;
static uint32_t s_disconnected_at;
static uint32_t s_next_attempt;
static uint32_t s_backoff = 2;

static bool s_ap_active;
static uint32_t s_ap_until;               /* keep the AP at least until then (uptime s) */
static char s_ap_ssid[33];

static bool sta_configured(void)
{
    return g_settings.wifi_ssid[0] != '\0';
}

static void ip_to_str(uint32_t addr, char *out)
{
    esp_ip4_addr_t a = { .addr = addr };
    snprintf(out, 16, IPSTR, IP2STR(&a));
}

/* ------------------------------------------------------------------------- */

static void apply_sta_config(void)
{
    wifi_config_t cfg = { 0 };
    strlcpy((char *)cfg.sta.ssid, g_settings.wifi_ssid, sizeof(cfg.sta.ssid));
    strlcpy((char *)cfg.sta.password, g_settings.wifi_pass, sizeof(cfg.sta.password));
    cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    cfg.sta.threshold.authmode = g_settings.wifi_pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    cfg.sta.pmf_cfg.capable = true;
    cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    esp_wifi_set_config(WIFI_IF_STA, &cfg);

    esp_netif_set_hostname(s_sta, g_settings.hostname);

    if (g_settings.static_ip && g_settings.ip[0]) {
        esp_netif_dhcpc_stop(s_sta);
        esp_netif_ip_info_t info = { 0 };
        info.ip.addr = ipaddr_addr(g_settings.ip);
        info.netmask.addr = ipaddr_addr(g_settings.netmask[0] ? g_settings.netmask : "255.255.255.0");
        info.gw.addr = ipaddr_addr(g_settings.gateway);
        esp_netif_set_ip_info(s_sta, &info);
        const char *dns = g_settings.dns[0] ? g_settings.dns : g_settings.gateway;
        if (dns[0]) {
            esp_netif_dns_info_t d = { 0 };
            d.ip.type = ESP_IPADDR_TYPE_V4;
            d.ip.u_addr.ip4.addr = ipaddr_addr(dns);
            esp_netif_set_dns_info(s_sta, ESP_NETIF_DNS_MAIN, &d);
        }
    } else {
        esp_netif_dhcpc_start(s_sta);  /* no-op if already running */
    }
}

static void ap_start(void)
{
    if (s_ap_active) return;
    wifi_config_t cfg = { 0 };
    strlcpy((char *)cfg.ap.ssid, s_ap_ssid, sizeof(cfg.ap.ssid));
    cfg.ap.ssid_len = strlen(s_ap_ssid);
    cfg.ap.channel = 1;
    cfg.ap.max_connection = 4;
    /* Before the administrator account exists the AP is open (first setup);
     * afterwards it is protected with the admin password. */
    bool open = !g_settings.admin_set || strlen(g_settings.ap_psk) < 8;
    if (open) {
        cfg.ap.authmode = WIFI_AUTH_OPEN;
    } else {
        cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
        strlcpy((char *)cfg.ap.password, g_settings.ap_psk, sizeof(cfg.ap.password));
    }
    cfg.ap.pmf_cfg.required = false;

    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &cfg);
    s_ap_active = true;
    dns_server_start();
    event_log(EVT_WARN, "Точка доступа %s включена (%s)", s_ap_ssid, open ? "открытая" : "WPA2");
}

static void ap_stop(void)
{
    if (!s_ap_active) return;
    dns_server_stop();
    esp_wifi_set_mode(WIFI_MODE_STA);
    s_ap_active = false;
    event_log(EVT_INFO, "Точка доступа выключена");
}

static int ap_client_count(void)
{
    if (!s_ap_active) return 0;
    wifi_sta_list_t list;
    if (esp_wifi_ap_get_sta_list(&list) != ESP_OK) return 0;
    return list.num;
}

/* ------------------------------------------------------------------------- */

static void on_wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            if (sta_configured()) s_next_attempt = 0;
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
            wifi_event_sta_disconnected_t *e = data;
            s_last_reason = e->reason;
            if (s_sta_connected) {
                s_sta_connected = false;
                s_ip_changed_down = true;
                s_disconnected_at = uptime_s();
                s_backoff = 2;
            }
            s_next_attempt = uptime_s() + s_backoff;
            s_backoff = s_backoff < 30 ? s_backoff * 2 : 30;
            break;
        }
        case WIFI_EVENT_AP_STACONNECTED:
            ESP_LOGI(TAG, "Client joined the access point");
            break;
        default:
            break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "Got IP " IPSTR, IP2STR(&e->ip_info.ip));
        s_sta_connected = true;
        s_connected_at = uptime_s();
        s_backoff = 2;
        s_ip_changed_up = true;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        if (s_sta_connected) {
            s_sta_connected = false;
            s_ip_changed_down = true;
            s_disconnected_at = uptime_s();
        }
    }
}

static void wifi_task(void *arg)
{
    (void)arg;
    s_disconnected_at = uptime_s();
    for (;;) {
        uint32_t now = uptime_s();

        if (s_ip_changed_down) {
            s_ip_changed_down = false;
            event_log(EVT_WARN, "WiFi: соединение потеряно (код %u)", s_last_reason);
            if (s_ip_cb) s_ip_cb(false);
        }
        if (s_ip_changed_up) {
            s_ip_changed_up = false;
            esp_netif_ip_info_t info;
            esp_netif_get_ip_info(s_sta, &info);
            event_log(EVT_OK, "WiFi: подключено к «%s», IP " IPSTR, g_settings.wifi_ssid, IP2STR(&info.ip));
            if (s_ip_cb) s_ip_cb(true);
        }

        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_reconnect_req) {
            s_reconnect_req = false;
            esp_wifi_disconnect();
            apply_sta_config();
            s_backoff = 2;
            s_next_attempt = now;
            s_disconnected_at = now;
        }

        if (!sta_configured()) {
            ap_start();   /* first setup */
        } else {
            if (!s_sta_connected && !s_scanning && now >= s_next_attempt) {
                /* With clients on the AP, retry rarely: each attempt makes the
                 * radio leave the AP channel. */
                s_next_attempt = now + (ap_client_count() > 0 ? 45 : 15);
                esp_wifi_connect();
            }
            if (!s_sta_connected && !s_ap_active &&
                now - s_disconnected_at >= CONFIG_WOL_STA_FALLBACK_S) {
                ESP_LOGW(TAG, "No WiFi for %d s, starting the recovery AP", CONFIG_WOL_STA_FALLBACK_S);
                ap_start();
                s_ap_until = now + 120;
            }
            if (s_ap_active && s_sta_connected && now >= s_ap_until &&
                now - s_connected_at >= 30 && ap_client_count() == 0) {
                ap_stop();
            }
        }
        xSemaphoreGive(s_lock);
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

/* ------------------------------------------------------------------------- */

void wifi_mgr_init(wifi_ip_cb_t cb)
{
    s_ip_cb = cb;
    s_lock = xSemaphoreCreateMutex();
    s_sta = esp_netif_create_default_wifi_sta();
    s_ap = esp_netif_create_default_wifi_ap();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, NULL, NULL));

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "%s-%02X%02X", CONFIG_WOL_SETUP_AP_PREFIX, mac[4], mac[5]);

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    apply_sta_config();
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);   /* mains powered: lowest latency */

    xTaskCreate(wifi_task, "wifi_mgr", 4096, NULL, 5, NULL);
}

void wifi_mgr_get_status(wifi_status_t *st)
{
    memset(st, 0, sizeof(*st));
    st->sta_configured = sta_configured();
    st->sta_connected = s_sta_connected;
    strlcpy(st->ssid, g_settings.wifi_ssid, sizeof(st->ssid));
    st->last_reason = s_last_reason;

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(st->mac, sizeof(st->mac), MACSTR, MAC2STR(mac));

    if (s_sta_connected) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            st->rssi = ap.rssi;
            st->channel = ap.primary;
        }
        esp_netif_ip_info_t info;
        if (esp_netif_get_ip_info(s_sta, &info) == ESP_OK) {
            ip_to_str(info.ip.addr, st->ip);
            ip_to_str(info.netmask.addr, st->netmask);
            ip_to_str(info.gw.addr, st->gateway);
        }
        esp_netif_dns_info_t dns;
        if (esp_netif_get_dns_info(s_sta, ESP_NETIF_DNS_MAIN, &dns) == ESP_OK &&
            dns.ip.type == ESP_IPADDR_TYPE_V4) {
            ip_to_str(dns.ip.u_addr.ip4.addr, st->dns);
        }
        st->connected_s = uptime_s() - s_connected_at;
    }

    st->ap_active = s_ap_active;
    if (s_ap_active) {
        strlcpy(st->ap_ssid, s_ap_ssid, sizeof(st->ap_ssid));
        st->ap_open = !g_settings.admin_set || strlen(g_settings.ap_psk) < 8;
        st->ap_clients = ap_client_count();
        esp_netif_ip_info_t info;
        if (esp_netif_get_ip_info(s_ap, &info) == ESP_OK) ip_to_str(info.ip.addr, st->ap_ip);
    }
}

bool wifi_mgr_sta_connected(void)
{
    return s_sta_connected;
}

bool wifi_mgr_get_sta_ip(esp_netif_ip_info_t *info)
{
    if (!s_sta_connected) return false;
    return esp_netif_get_ip_info(s_sta, info) == ESP_OK && info->ip.addr != 0;
}

esp_netif_t *wifi_mgr_sta_netif(void)
{
    return s_sta;
}

bool wifi_mgr_ap_active(void)
{
    return s_ap_active;
}

void wifi_mgr_reconnect(void)
{
    s_reconnect_req = true;
}

void wifi_mgr_start_recovery_ap(uint32_t seconds)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    ap_start();
    s_ap_until = uptime_s() + seconds;
    xSemaphoreGive(s_lock);
}

int wifi_mgr_scan(wifi_ap_record_t *out, int max)
{
    s_scanning = true;
    /* A connection attempt in progress makes the scan fail: stop it first */
    if (!s_sta_connected && sta_configured()) {
        esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    wifi_scan_config_t sc = { .show_hidden = false };
    esp_err_t err = esp_wifi_scan_start(&sc, true);
    int n = -1;
    if (err == ESP_OK) {
        uint16_t num = (uint16_t)max;
        if (esp_wifi_scan_get_ap_records(&num, out) == ESP_OK) n = num;
    } else {
        ESP_LOGW(TAG, "Scan failed: %s", esp_err_to_name(err));
    }
    s_next_attempt = uptime_s() + 1;
    s_scanning = false;
    return n;
}

void wifi_mgr_set_hostname(const char *hostname)
{
    esp_netif_set_hostname(s_sta, hostname);
}
