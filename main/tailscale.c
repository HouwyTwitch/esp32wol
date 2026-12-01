#include "tailscale.h"

#include <ctype.h>
#include <string.h>
#include "esp_log.h"
#include "event_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "microlink.h"
#include "settings.h"

static const char *TAG = "tailscale";

typedef enum { CMD_NET_UP, CMD_NET_DOWN, CMD_RESTART, CMD_LOGOUT } ts_cmd_t;

static QueueHandle_t s_q;
static SemaphoreHandle_t s_lock;     /* guards s_ml against destroy while reading */
static microlink_t *s_ml;
static volatile bool s_net_up;
static bool s_was_up;                /* the network was up at least once since start */

/* microlink keeps pointers to these: only change them while it is destroyed */
static char s_key[SETTINGS_TS_KEY_MAX + 1];
static char s_name[SETTINGS_HOSTNAME_MAX + 1];
static char s_ctrl[SETTINGS_TS_HOST_MAX + 1];
static uint8_t s_pubkey[32];

static const char *state_name(microlink_state_t st)
{
    switch (st) {
    case ML_STATE_IDLE:         return "idle";
    case ML_STATE_WIFI_WAIT:    return "waiting_network";
    case ML_STATE_CONNECTING:   return "connecting";
    case ML_STATE_REGISTERING:  return "registering";
    case ML_STATE_CONNECTED:    return "connected";
    case ML_STATE_RECONNECTING: return "reconnecting";
    case ML_STATE_ERROR:        return "error";
    case ML_STATE_AUTH_FAILED:  return "auth_failed";
    case ML_STATE_NEEDS_LOGIN:  return "needs_login";
    }
    return "unknown";
}

static void on_state(microlink_t *ml, microlink_state_t state, void *ctx)
{
    (void)ctx;
    if (state == ML_STATE_CONNECTED) {
        char ip[16];
        microlink_ip_to_str(microlink_get_vpn_ip(ml), ip);
        event_log(EVT_OK, "Tailscale: подключено, адрес %s", ip);
    } else if (state == ML_STATE_AUTH_FAILED) {
        event_log(EVT_ERROR, "Tailscale: ключ авторизации отклонён или истёк");
    } else if (state == ML_STATE_RECONNECTING) {
        event_log(EVT_WARN, "Tailscale: переподключение");
    }
}

static bool hex_to_key(const char *hex, uint8_t out[32])
{
    if (strlen(hex) != 64) return false;
    for (int i = 0; i < 32; i++) {
        unsigned v;
        char b[3] = { hex[2 * i], hex[2 * i + 1], 0 };
        if (!isxdigit((unsigned char)b[0]) || !isxdigit((unsigned char)b[1])) return false;
        sscanf(b, "%2x", &v);
        out[i] = (uint8_t)v;
    }
    return true;
}

static void client_destroy(void)
{
    if (!s_ml) return;
    ESP_LOGI(TAG, "Stopping");
    for (int i = 0; i < 4; i++) {
        if (microlink_stop(s_ml) == ESP_OK) break;
        ESP_LOGW(TAG, "Stop timed out, retrying");
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    microlink_t *ml = s_ml;
    s_ml = NULL;
    xSemaphoreGive(s_lock);
    microlink_destroy(ml);
}

static void client_create(void)
{
    if (s_ml || !g_settings.ts_enabled || !s_net_up) return;

    settings_lock();
    strlcpy(s_key, g_settings.ts_authkey, sizeof(s_key));
    strlcpy(s_name, settings_ts_hostname(), sizeof(s_name));
    strlcpy(s_ctrl, g_settings.ts_ctrl_host, sizeof(s_ctrl));
    bool have_pubkey = hex_to_key(g_settings.ts_ctrl_pubkey, s_pubkey);
    settings_unlock();

    microlink_config_t cfg = {
        .auth_key = s_key[0] ? s_key : NULL,   /* NULL = interactive login link */
        .device_name = s_name,
        .ctrl_host = s_ctrl[0] ? s_ctrl : NULL,
        .ctrl_noise_pubkey = (s_ctrl[0] && have_pubkey) ? s_pubkey : NULL,
    };
    microlink_t *ml = microlink_init(&cfg);
    if (!ml) {
        event_log(EVT_ERROR, "Tailscale: не удалось инициализировать клиент");
        return;
    }
    microlink_set_state_callback(ml, on_state, NULL);
    if (microlink_start(ml) != ESP_OK) {
        event_log(EVT_ERROR, "Tailscale: не удалось запустить клиент");
        microlink_destroy(ml);
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_ml = ml;
    xSemaphoreGive(s_lock);
    s_was_up = true;
    event_log(EVT_INFO, "Tailscale: подключение как «%s»%s", s_name,
              s_key[0] ? "" : " (вход по ссылке)");
}

static void ts_task(void *arg)
{
    (void)arg;
    ts_cmd_t cmd;
    for (;;) {
        if (xQueueReceive(s_q, &cmd, portMAX_DELAY) != pdTRUE) continue;
        switch (cmd) {
        case CMD_NET_UP:
            if (!s_ml) {
                client_create();
            } else if (s_was_up) {
                /* Same handle, new network path: re-open sockets, keep the session */
                ESP_LOGI(TAG, "Network back, rebinding");
                microlink_rebind(s_ml);
            }
            break;
        case CMD_NET_DOWN:
            break;   /* MicroLink retries by itself */
        case CMD_RESTART:
            client_destroy();
            client_create();
            break;
        case CMD_LOGOUT:
            client_destroy();
            microlink_factory_reset();
            event_log(EVT_WARN, "Tailscale: ключи узла удалены");
            client_create();
            break;
        }
    }
}

void ts_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_q = xQueueCreate(8, sizeof(ts_cmd_t));
    xTaskCreate(ts_task, "ts_ctl", 6144, NULL, 4, NULL);
}

static void post(ts_cmd_t cmd)
{
    xQueueSend(s_q, &cmd, 0);
}

void ts_network_changed(bool up)
{
    s_net_up = up;
    post(up ? CMD_NET_UP : CMD_NET_DOWN);
}

void ts_restart(void)
{
    post(CMD_RESTART);
}

void ts_logout(void)
{
    post(CMD_LOGOUT);
}

void ts_get_status(ts_status_t *st)
{
    memset(st, 0, sizeof(*st));
    st->enabled = g_settings.ts_enabled;
    strlcpy(st->hostname, settings_ts_hostname(), sizeof(st->hostname));
    strlcpy(st->ctrl_host, g_settings.ts_ctrl_host[0] ? g_settings.ts_ctrl_host : "controlplane.tailscale.com",
            sizeof(st->ctrl_host));
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_ml) {
        st->state = !st->enabled ? "disabled" : (s_net_up ? "starting" : "waiting_network");
    } else {
        microlink_state_t state = microlink_get_state(s_ml);
        st->state = state_name(state);
        uint32_t ip = microlink_get_vpn_ip(s_ml);
        if (ip) microlink_ip_to_str(ip, st->vpn_ip);
        st->peer_count = microlink_get_peer_count(s_ml);
        if (state == ML_STATE_NEEDS_LOGIN) {
            microlink_get_auth_url(s_ml, st->auth_url, sizeof(st->auth_url));
        }
    }
    xSemaphoreGive(s_lock);
}

bool ts_connected(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool c = s_ml && microlink_is_connected(s_ml);
    xSemaphoreGive(s_lock);
    return c;
}

bool ts_attention(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool a = false;
    if (s_ml) {
        microlink_state_t st = microlink_get_state(s_ml);
        a = st == ML_STATE_NEEDS_LOGIN || st == ML_STATE_AUTH_FAILED || st == ML_STATE_ERROR;
    }
    xSemaphoreGive(s_lock);
    return a;
}

void ts_peers_to_json(cJSON *array)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_ml) {
        int n = microlink_get_peer_count(s_ml);
        for (int i = 0; i < n; i++) {
            microlink_peer_info_t info;
            memset(&info, 0, sizeof(info));
            if (microlink_get_peer_info(s_ml, i, &info) != ESP_OK || info.vpn_ip == 0) continue;
            info.hostname[sizeof(info.hostname) - 1] = '\0';
            char ip[16];
            microlink_ip_to_str(info.vpn_ip, ip);
            /* "laptop.tail1234.ts.net." -> name "laptop", keep the FQDN too */
            char name[64];
            strlcpy(name, info.hostname, sizeof(name));
            char *dot = strchr(name, '.');
            if (dot) *dot = '\0';
            size_t fl = strlen(info.hostname);
            if (fl > 0 && info.hostname[fl - 1] == '.') info.hostname[fl - 1] = '\0';

            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "name", name[0] ? name : ip);
            cJSON_AddStringToObject(o, "fqdn", info.hostname);
            cJSON_AddStringToObject(o, "ip", ip);
            cJSON_AddBoolToObject(o, "online", info.online);
            cJSON_AddBoolToObject(o, "direct", info.direct_path);
            cJSON_AddItemToArray(array, o);
        }
    }
    xSemaphoreGive(s_lock);
}
