/*
 * ESP32-S3 Wake-on-LAN gateway
 *
 *  - joins the home WiFi (setup / recovery access point when it cannot)
 *  - joins a tailnet with MicroLink, so the web UI is reachable from anywhere
 *  - scans the LAN, keeps a list of computers and sends magic packets
 */
#include <string.h>
#include "auth.h"
#include "button.h"
#include "devices.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_ota_ops.h"
#include "event_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mdns.h"
#include "monitor.h"
#include "nvs_flash.h"
#include "scanner.h"
#include "settings.h"
#include "status_led.h"
#include "tailscale.h"
#include "web_server.h"
#include "wifi_mgr.h"

static const char *TAG = "main";

static bool s_sntp_started;

static void on_network(bool up)
{
    ts_network_changed(up);
    if (up && !s_sntp_started) {
        esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        cfg.start = true;
        if (esp_netif_sntp_init(&cfg) == ESP_OK) s_sntp_started = true;
    }
}

static void mdns_start(void)
{
    if (mdns_init() != ESP_OK) {
        ESP_LOGW(TAG, "mDNS init failed");
        return;
    }
    mdns_hostname_set(g_settings.hostname);
    mdns_instance_name_set("ESP32 Wake-on-LAN");
    mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
}

/* A firmware installed over the web UI boots as "pending verify": keep it
 * once the web server runs and the network is up, roll back otherwise. */
static void ota_confirm_task(void *arg)
{
    (void)arg;
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(run, &st) != ESP_OK || st != ESP_OTA_IMG_PENDING_VERIFY) {
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGW(TAG, "New firmware: waiting for the network before confirming it");
    for (int i = 0; i < 240; i++) {   /* 2 minutes */
        bool setup_mode = g_settings.wifi_ssid[0] == '\0';
        if (wifi_mgr_sta_connected() || setup_mode) {
            esp_ota_mark_app_valid_cancel_rollback();
            event_log(EVT_OK, "Новая прошивка %s подтверждена", esp_app_get_description()->version);
            vTaskDelete(NULL);
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    ESP_LOGE(TAG, "No network with the new firmware, rolling back");
    esp_ota_mark_app_invalid_rollback_and_reboot();
    vTaskDelete(NULL);
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    event_log_init();
    settings_init();
    status_led_init();
    status_led_set_mode(LED_BOOT);
    auth_init();
    devices_init();
    scanner_init();

    const esp_app_desc_t *app = esp_app_get_description();
    event_log(EVT_INFO, "Запуск %s, прошивка %s", g_settings.hostname, app->version);

    ts_init();
    wifi_mgr_init(on_network);
    mdns_start();
    button_init();
    ESP_ERROR_CHECK(web_server_start());
    monitor_init();
    xTaskCreate(ota_confirm_task, "ota_ok", 3072, NULL, 2, NULL);

    /* Status LED follows the connection state */
    for (;;) {
        led_mode_t mode;
        if (wifi_mgr_ap_active() && !wifi_mgr_sta_connected()) mode = LED_SETUP;
        else if (!wifi_mgr_sta_connected()) mode = LED_CONNECTING;
        else if (!g_settings.ts_enabled || ts_connected()) mode = LED_ONLINE;
        else if (ts_attention()) mode = LED_TS_ATTENTION;
        else mode = LED_TS_PENDING;
        status_led_set_mode(mode);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
