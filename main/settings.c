#include "settings.h"

#include <string.h>
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

static const char *TAG = "settings";
static const char *NS = "wolcfg";

settings_t g_settings;
static SemaphoreHandle_t s_lock;

static void defaults(settings_t *s)
{
    memset(s, 0, sizeof(*s));
    strlcpy(s->hostname, CONFIG_WOL_DEFAULT_HOSTNAME, sizeof(s->hostname));
    strlcpy(s->admin_user, "admin", sizeof(s->admin_user));
    s->led_brightness = 24;
    s->session_hours = 24 * 30;
    s->ts_enabled = false;
    strlcpy(s->netmask, "255.255.255.0", sizeof(s->netmask));
}

static void get_str(nvs_handle_t h, const char *key, char *dst, size_t size)
{
    size_t len = size;
    if (nvs_get_str(h, key, dst, &len) != ESP_OK) {
        /* keep the default */
    }
    dst[size - 1] = '\0';
}

static void get_u8(nvs_handle_t h, const char *key, uint8_t *dst)
{
    uint8_t v;
    if (nvs_get_u8(h, key, &v) == ESP_OK) *dst = v;
}

static void get_bool(nvs_handle_t h, const char *key, bool *dst)
{
    uint8_t v;
    if (nvs_get_u8(h, key, &v) == ESP_OK) *dst = v != 0;
}

static void get_blob(nvs_handle_t h, const char *key, void *dst, size_t size)
{
    size_t len = size;
    uint8_t tmp[64];
    if (size > sizeof(tmp)) return;
    if (nvs_get_blob(h, key, tmp, &len) == ESP_OK && len == size) memcpy(dst, tmp, size);
}

esp_err_t settings_init(void)
{
    s_lock = xSemaphoreCreateRecursiveMutex();
    defaults(&g_settings);

    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "No saved settings, using defaults");
        return ESP_OK;
    }
    if (err != ESP_OK) return err;

    settings_t *s = &g_settings;
    get_str(h, "hostname", s->hostname, sizeof(s->hostname));
    get_u8(h, "led", &s->led_brightness);
    uint16_t hours;
    if (nvs_get_u16(h, "sess_h", &hours) == ESP_OK && hours > 0) s->session_hours = hours;

    get_str(h, "ssid", s->wifi_ssid, sizeof(s->wifi_ssid));
    get_str(h, "wpass", s->wifi_pass, sizeof(s->wifi_pass));
    get_bool(h, "static", &s->static_ip);
    get_str(h, "ip", s->ip, sizeof(s->ip));
    get_str(h, "mask", s->netmask, sizeof(s->netmask));
    get_str(h, "gw", s->gateway, sizeof(s->gateway));
    get_str(h, "dns", s->dns, sizeof(s->dns));

    get_bool(h, "adm_set", &s->admin_set);
    get_str(h, "adm_user", s->admin_user, sizeof(s->admin_user));
    get_blob(h, "pw_salt", s->pw_salt, sizeof(s->pw_salt));
    get_blob(h, "pw_hash", s->pw_hash, sizeof(s->pw_hash));
    uint32_t iter;
    if (nvs_get_u32(h, "pw_iter", &iter) == ESP_OK) s->pw_iter = iter;
    get_str(h, "ap_psk", s->ap_psk, sizeof(s->ap_psk));

    get_bool(h, "ts_en", &s->ts_enabled);
    get_str(h, "ts_key", s->ts_authkey, sizeof(s->ts_authkey));
    get_str(h, "ts_host", s->ts_hostname, sizeof(s->ts_hostname));
    get_str(h, "ts_ctrl", s->ts_ctrl_host, sizeof(s->ts_ctrl_host));
    get_str(h, "ts_ctrlk", s->ts_ctrl_pubkey, sizeof(s->ts_ctrl_pubkey));

    nvs_close(h);
    if (s->hostname[0] == '\0') strlcpy(s->hostname, CONFIG_WOL_DEFAULT_HOSTNAME, sizeof(s->hostname));
    ESP_LOGI(TAG, "Loaded: host=%s ssid=%s admin=%s ts=%d", s->hostname, s->wifi_ssid,
             s->admin_set ? "set" : "not set", s->ts_enabled);
    return ESP_OK;
}

void settings_lock(void)
{
    xSemaphoreTakeRecursive(s_lock, portMAX_DELAY);
}

void settings_unlock(void)
{
    xSemaphoreGiveRecursive(s_lock);
}

esp_err_t settings_save(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    const settings_t *s = &g_settings;

#define CHK(x) do { esp_err_t e_ = (x); if (e_ != ESP_OK && err == ESP_OK) err = e_; } while (0)
    CHK(nvs_set_str(h, "hostname", s->hostname));
    CHK(nvs_set_u8(h, "led", s->led_brightness));
    CHK(nvs_set_u16(h, "sess_h", s->session_hours));

    CHK(nvs_set_str(h, "ssid", s->wifi_ssid));
    CHK(nvs_set_str(h, "wpass", s->wifi_pass));
    CHK(nvs_set_u8(h, "static", s->static_ip));
    CHK(nvs_set_str(h, "ip", s->ip));
    CHK(nvs_set_str(h, "mask", s->netmask));
    CHK(nvs_set_str(h, "gw", s->gateway));
    CHK(nvs_set_str(h, "dns", s->dns));

    CHK(nvs_set_u8(h, "adm_set", s->admin_set));
    CHK(nvs_set_str(h, "adm_user", s->admin_user));
    CHK(nvs_set_blob(h, "pw_salt", s->pw_salt, sizeof(s->pw_salt)));
    CHK(nvs_set_blob(h, "pw_hash", s->pw_hash, sizeof(s->pw_hash)));
    CHK(nvs_set_u32(h, "pw_iter", s->pw_iter));
    CHK(nvs_set_str(h, "ap_psk", s->ap_psk));

    CHK(nvs_set_u8(h, "ts_en", s->ts_enabled));
    CHK(nvs_set_str(h, "ts_key", s->ts_authkey));
    CHK(nvs_set_str(h, "ts_host", s->ts_hostname));
    CHK(nvs_set_str(h, "ts_ctrl", s->ts_ctrl_host));
    CHK(nvs_set_str(h, "ts_ctrlk", s->ts_ctrl_pubkey));
#undef CHK

    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) ESP_LOGE(TAG, "Save failed: %s", esp_err_to_name(err));
    return err;
}

esp_err_t settings_factory_reset(void)
{
    ESP_LOGW(TAG, "Factory reset: erasing NVS");
    esp_wifi_stop();
    nvs_flash_deinit();
    return nvs_flash_erase();
}

const char *settings_ts_hostname(void)
{
    return g_settings.ts_hostname[0] ? g_settings.ts_hostname : g_settings.hostname;
}
