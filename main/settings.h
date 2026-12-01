#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define SETTINGS_HOSTNAME_MAX   32
#define SETTINGS_SSID_MAX       32
#define SETTINGS_WIFI_PASS_MAX  64
#define SETTINGS_USER_MAX       32
#define SETTINGS_TS_KEY_MAX     127
#define SETTINGS_TS_HOST_MAX    63
#define SETTINGS_IP_MAX         15

typedef struct {
    /* Device */
    char hostname[SETTINGS_HOSTNAME_MAX + 1];
    uint8_t led_brightness;             /* 0 = LED off */
    uint16_t session_hours;             /* lifetime of a "remember me" login */

    /* WiFi station */
    char wifi_ssid[SETTINGS_SSID_MAX + 1];
    char wifi_pass[SETTINGS_WIFI_PASS_MAX + 1];
    bool static_ip;
    char ip[SETTINGS_IP_MAX + 1];
    char netmask[SETTINGS_IP_MAX + 1];
    char gateway[SETTINGS_IP_MAX + 1];
    char dns[SETTINGS_IP_MAX + 1];

    /* Administrator (PBKDF2-HMAC-SHA256) */
    bool admin_set;
    char admin_user[SETTINGS_USER_MAX + 1];
    uint8_t pw_salt[16];
    uint8_t pw_hash[32];
    uint32_t pw_iter;
    char ap_psk[SETTINGS_WIFI_PASS_MAX + 1];   /* WPA2 key of the recovery AP */

    /* Tailscale */
    bool ts_enabled;
    char ts_authkey[SETTINGS_TS_KEY_MAX + 1];
    char ts_hostname[SETTINGS_HOSTNAME_MAX + 1]; /* empty = hostname */
    char ts_ctrl_host[SETTINGS_TS_HOST_MAX + 1]; /* empty = Tailscale */
    char ts_ctrl_pubkey[65];                     /* hex, for Headscale */
} settings_t;

/** Global settings. Modify only between settings_lock() and settings_unlock(). */
extern settings_t g_settings;

esp_err_t settings_init(void);
void settings_lock(void);
void settings_unlock(void);
/** Persist g_settings to NVS (call with the lock held). */
esp_err_t settings_save(void);
/** Erase all settings, devices, WiFi and Tailscale state. */
esp_err_t settings_factory_reset(void);

/** Hostname for the tailnet (ts_hostname or hostname). */
const char *settings_ts_hostname(void);
