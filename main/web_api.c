/*
 * REST API used by the web UI. All responses are JSON.
 *
 * Every endpoint except /api/session, /api/login and (before the first setup)
 * /api/setup + /api/wifi/scan needs a valid session cookie; state-changing
 * requests also need the "X-Requested-With: wol" header (CSRF protection).
 */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "auth.h"
#include "devices.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "event_log.h"
#include "mdns.h"
#include "monitor.h"
#include "netutil.h"
#include "scanner.h"
#include "settings.h"
#include "status_led.h"
#include "tailscale.h"
#include "web_internal.h"
#include "wifi_mgr.h"
#include "wol.h"

static const char *TAG = "api";

/* ------------------------------------------------------------- validation */

static const char *json_str(const cJSON *obj, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

static bool json_has(const cJSON *obj, const char *key)
{
    return cJSON_GetObjectItemCaseSensitive(obj, key) != NULL;
}

static bool json_bool(const cJSON *obj, const char *key, bool def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def;
}

static int json_int(const cJSON *obj, const char *key, int def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsNumber(v) ? v->valueint : def;
}

static bool valid_hostname(const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (n == 0 || n > SETTINGS_HOSTNAME_MAX || s[0] == '-' || s[n - 1] == '-') return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!(islower((unsigned char)c) || isdigit((unsigned char)c) || c == '-')) return false;
    }
    return true;
}

static bool valid_username(const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (n == 0 || n > SETTINGS_USER_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!(isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-')) return false;
    }
    return true;
}

static bool valid_password(const char *s)
{
    size_t n = s ? strlen(s) : 0;
    return n >= 8 && n <= 63;
}

static bool valid_wifi_pass(const char *s)
{
    size_t n = s ? strlen(s) : 0;
    return n == 0 || (n >= 8 && n <= 63);
}

static bool valid_host_or_ip(const char *s, size_t max)
{
    size_t n = strlen(s);
    if (n == 0 || n > max) return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!(isalnum((unsigned char)c) || c == '.' || c == '-')) return false;
    }
    return true;
}

static bool valid_ip_or_empty(const char *s)
{
    uint32_t a;
    return !s || !s[0] || ip_parse(s, &a);
}

static bool printable(const char *s)
{
    for (; *s; s++) if ((unsigned char)*s < 0x20) return false;
    return true;
}

/* -------------------------------------------------------------- sessions */

static esp_err_t set_session_cookie(httpd_req_t *req, bool remember, char *buf, size_t len)
{
    char token[AUTH_TOKEN_LEN + 1];
    uint32_t age = auth_session_create(remember, token);
    if (remember) {
        snprintf(buf, len, SESSION_COOKIE "=%s; Path=/; HttpOnly; SameSite=Strict; Max-Age=%lu",
                 token, (unsigned long)age);
    } else {
        snprintf(buf, len, SESSION_COOKIE "=%s; Path=/; HttpOnly; SameSite=Strict", token);
    }
    return httpd_resp_set_hdr(req, "Set-Cookie", buf);
}

static esp_err_t api_session(httpd_req_t *req)
{
    bool authed = g_settings.admin_set && web_is_authenticated(req);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "setup_required", !g_settings.admin_set);
    cJSON_AddBoolToObject(o, "authenticated", authed);
    cJSON_AddStringToObject(o, "hostname", g_settings.hostname);
    if (authed) {
        cJSON_AddStringToObject(o, "user", g_settings.admin_user);
        cJSON_AddStringToObject(o, "version", esp_app_get_description()->version);
    }
    if (!g_settings.admin_set) {
        wifi_status_t ws;
        wifi_mgr_get_status(&ws);
        cJSON_AddStringToObject(o, "ap_ssid", ws.ap_ssid);
    }
    return web_send_json(req, o);
}

static esp_err_t api_login(httpd_req_t *req)
{
    if (!g_settings.admin_set) return web_send_error(req, 403, "setup_required");
    if (!web_has_csrf_header(req)) return web_send_error(req, 403, "csrf");
    uint32_t ip = 0;
    web_client_ip(req, &ip);
    uint32_t wait = auth_throttle_check(ip);
    if (wait) {
        char msg[96];
        snprintf(msg, sizeof(msg), "Слишком много попыток. Повторите через %lu с", (unsigned long)wait);
        return web_send_error(req, 429, msg);
    }
    cJSON *body = web_read_json(req);
    if (!body) return web_send_error(req, 400, "Некорректный запрос");
    const char *user = json_str(body, "username");
    const char *pass = json_str(body, "password");
    bool remember = json_bool(body, "remember", false);
    bool ok = auth_check_credentials(user, pass);
    cJSON_Delete(body);
    if (!ok) {
        auth_throttle_fail(ip);
        return web_send_error(req, 401, "Неверное имя пользователя или пароль");
    }
    auth_throttle_success(ip);
    char cookie[160];
    set_session_cookie(req, remember, cookie, sizeof(cookie));
    event_log(EVT_INFO, "Вход в веб-интерфейс");
    return web_send_ok(req);
}

static esp_err_t api_logout(httpd_req_t *req)
{
    char token[AUTH_TOKEN_LEN + 8];
    size_t len = sizeof(token);
    if (httpd_req_get_cookie_val(req, SESSION_COOKIE, token, &len) == ESP_OK) auth_session_destroy(token);
    httpd_resp_set_hdr(req, "Set-Cookie", SESSION_COOKIE "=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
    return web_send_ok(req);
}

/* ----------------------------------------------------------------- setup */

static esp_err_t api_setup(httpd_req_t *req)
{
    if (g_settings.admin_set) return web_send_error(req, 409, "Устройство уже настроено");
    if (!web_has_csrf_header(req)) return web_send_error(req, 403, "csrf");
    cJSON *body = web_read_json(req);
    if (!body) return web_send_error(req, 400, "Некорректный запрос");

    const char *user = json_str(body, "username");
    const char *pass = json_str(body, "password");
    const char *host = json_str(body, "hostname");
    const char *ssid = json_str(body, "wifi_ssid");
    const char *wpass = json_str(body, "wifi_pass");
    const char *tskey = json_str(body, "ts_authkey");
    bool ts_en = json_bool(body, "ts_enabled", false);
    const char *err = NULL;

    if (!valid_username(user)) err = "Имя пользователя: латиница, цифры, . _ - (до 32 символов)";
    else if (!valid_password(pass)) err = "Пароль должен быть от 8 до 63 символов";
    else if (host && host[0] && !valid_hostname(host)) err = "Имя устройства: строчная латиница, цифры и дефис";
    else if (!ssid || !ssid[0] || strlen(ssid) > SETTINGS_SSID_MAX) err = "Укажите сеть WiFi";
    else if (wpass && !valid_wifi_pass(wpass)) err = "Пароль WiFi: 8–63 символа или пусто для открытой сети";
    else if (tskey && (strlen(tskey) > SETTINGS_TS_KEY_MAX || !printable(tskey))) err = "Слишком длинный ключ Tailscale";
    if (err) {
        cJSON_Delete(body);
        return web_send_error(req, 400, err);
    }

    settings_lock();
    if (host && host[0]) strlcpy(g_settings.hostname, host, sizeof(g_settings.hostname));
    strlcpy(g_settings.wifi_ssid, ssid, sizeof(g_settings.wifi_ssid));
    strlcpy(g_settings.wifi_pass, wpass ? wpass : "", sizeof(g_settings.wifi_pass));
    g_settings.static_ip = false;
    g_settings.ts_enabled = ts_en;
    strlcpy(g_settings.ts_authkey, tskey ? tskey : "", sizeof(g_settings.ts_authkey));
    settings_save();
    settings_unlock();
    esp_err_t e = auth_set_credentials(user, pass);
    cJSON_Delete(body);
    if (e != ESP_OK) return web_send_error(req, 500, "Не удалось сохранить настройки");

    mdns_hostname_set(g_settings.hostname);
    wifi_mgr_reconnect();
    wifi_mgr_start_recovery_ap(300);   /* keep the setup AP so the browser sees the result */
    if (ts_en) ts_restart();
    event_log(EVT_OK, "Первоначальная настройка завершена");

    char cookie[160];
    set_session_cookie(req, true, cookie, sizeof(cookie));
    return web_send_ok(req);
}

/* ---------------------------------------------------------------- status */

static void add_wifi_status(cJSON *o)
{
    wifi_status_t ws;
    wifi_mgr_get_status(&ws);
    cJSON *w = cJSON_AddObjectToObject(o, "wifi");
    cJSON_AddBoolToObject(w, "configured", ws.sta_configured);
    cJSON_AddBoolToObject(w, "connected", ws.sta_connected);
    cJSON_AddStringToObject(w, "ssid", ws.ssid);
    cJSON_AddNumberToObject(w, "rssi", ws.rssi);
    cJSON_AddNumberToObject(w, "channel", ws.channel);
    cJSON_AddStringToObject(w, "ip", ws.ip);
    cJSON_AddStringToObject(w, "netmask", ws.netmask);
    cJSON_AddStringToObject(w, "gateway", ws.gateway);
    cJSON_AddStringToObject(w, "dns", ws.dns);
    cJSON_AddStringToObject(w, "mac", ws.mac);
    cJSON_AddNumberToObject(w, "connected_s", ws.connected_s);
    cJSON_AddNumberToObject(w, "last_reason", ws.last_reason);
    cJSON_AddBoolToObject(w, "ap_active", ws.ap_active);
    cJSON_AddStringToObject(w, "ap_ssid", ws.ap_ssid);
    cJSON_AddStringToObject(w, "ap_ip", ws.ap_ip);
    cJSON_AddBoolToObject(w, "ap_open", ws.ap_open);
    cJSON_AddNumberToObject(w, "ap_clients", ws.ap_clients);
}

static esp_err_t api_status(httpd_req_t *req)
{
    if (web_guard(req, false) != ESP_OK) return ESP_OK;
    monitor_touch();
    cJSON *o = cJSON_CreateObject();

    const esp_app_desc_t *app = esp_app_get_description();
    cJSON *d = cJSON_AddObjectToObject(o, "device");
    cJSON_AddStringToObject(d, "hostname", g_settings.hostname);
    cJSON_AddStringToObject(d, "version", app->version);
    cJSON_AddStringToObject(d, "idf", app->idf_ver);
    char built[40];
    snprintf(built, sizeof(built), "%s %s", app->date, app->time);
    cJSON_AddStringToObject(d, "built", built);
    cJSON_AddNumberToObject(d, "uptime", uptime_s());
    cJSON_AddNumberToObject(d, "time", (double)wall_time());
    cJSON_AddNumberToObject(d, "heap_free", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(d, "heap_min", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(d, "psram_free", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    cJSON_AddNumberToObject(d, "psram_total", heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
    const esp_partition_t *run = esp_ota_get_running_partition();
    cJSON_AddStringToObject(d, "partition", run ? run->label : "");
    cJSON_AddNumberToObject(d, "reset_reason", esp_reset_reason());

    add_wifi_status(o);

    ts_status_t ts;
    ts_get_status(&ts);
    cJSON *t = cJSON_AddObjectToObject(o, "tailscale");
    cJSON_AddBoolToObject(t, "enabled", ts.enabled);
    cJSON_AddStringToObject(t, "state", ts.state);
    cJSON_AddStringToObject(t, "ip", ts.vpn_ip);
    cJSON_AddStringToObject(t, "hostname", ts.hostname);
    cJSON_AddNumberToObject(t, "peers", ts.peer_count);
    cJSON_AddStringToObject(t, "auth_url", ts.auth_url);
    cJSON_AddStringToObject(t, "control", ts.ctrl_host);

    device_status_t *st = calloc(CONFIG_WOL_MAX_DEVICES, sizeof(device_status_t));
    int n = st ? devices_snapshot(NULL, st, CONFIG_WOL_MAX_DEVICES) : 0;
    int online = 0;
    for (int i = 0; i < n; i++) if (st[i].state == DEV_ONLINE) online++;
    free(st);
    cJSON *c = cJSON_AddObjectToObject(o, "devices");
    cJSON_AddNumberToObject(c, "total", n);
    cJSON_AddNumberToObject(c, "online", online);
    return web_send_json(req, o);
}

/* --------------------------------------------------------------- devices */

static const char *const ICONS[] = { "desktop", "laptop", "server", "nas", "tv", "console", "router", "other" };

static cJSON *device_json(const device_t *d, const device_status_t *st, uint32_t now)
{
    static const char *const states[] = { "unknown", "online", "offline" };
    char mac[18];
    mac_format(d->mac, mac);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "id", d->id);
    cJSON_AddStringToObject(o, "name", d->name);
    cJSON_AddStringToObject(o, "mac", mac);
    cJSON_AddStringToObject(o, "ip", d->ip);
    cJSON_AddStringToObject(o, "target", d->target);
    cJSON_AddNumberToObject(o, "port", d->port ? d->port : 9);
    if (d->has_secureon) {
        char so[18];
        mac_format(d->secureon, so);
        cJSON_AddStringToObject(o, "secureon", so);
    } else {
        cJSON_AddStringToObject(o, "secureon", "");
    }
    cJSON_AddStringToObject(o, "icon", d->icon[0] ? d->icon : "desktop");
    cJSON_AddStringToObject(o, "state", states[st->state]);
    cJSON_AddNumberToObject(o, "rtt", st->rtt_ms);
    cJSON_AddStringToObject(o, "seen_ip", st->seen_ip);
    if (st->last_seen) cJSON_AddNumberToObject(o, "seen_ago", now - st->last_seen);
    else cJSON_AddNullToObject(o, "seen_ago");
    if (st->last_wake) cJSON_AddNumberToObject(o, "wake_ago", now - st->last_wake);
    else cJSON_AddNullToObject(o, "wake_ago");
    cJSON_AddBoolToObject(o, "waking", st->fast_until > now && st->state != DEV_ONLINE);
    return o;
}

/* Fill a device from JSON. Returns an error message or NULL. */
static const char *device_from_json(const cJSON *j, device_t *d)
{
    const char *name = json_str(j, "name");
    const char *mac = json_str(j, "mac");
    const char *ip = json_str(j, "ip");
    const char *target = json_str(j, "target");
    const char *secureon = json_str(j, "secureon");
    const char *icon = json_str(j, "icon");
    int port = json_int(j, "port", 9);

    if (!name || !name[0] || strlen(name) > DEVICE_NAME_MAX || !printable(name)) return "Укажите имя (до 47 символов)";
    if (!mac || !mac_parse(mac, d->mac) || !mac_is_valid_unicast(d->mac)) return "Некорректный MAC-адрес";
    if (!valid_ip_or_empty(ip)) return "Некорректный IP-адрес";
    if (target && target[0] && !valid_host_or_ip(target, DEVICE_TARGET_MAX)) return "Некорректный адрес назначения";
    if (port < 1 || port > 65535) return "Порт должен быть от 1 до 65535";
    d->has_secureon = false;
    if (secureon && secureon[0]) {
        if (!mac_parse(secureon, d->secureon)) return "SecureOn: 6 байт в шестнадцатеричном виде";
        d->has_secureon = true;
    }
    strlcpy(d->name, name, sizeof(d->name));
    strlcpy(d->ip, ip ? ip : "", sizeof(d->ip));
    strlcpy(d->target, target ? target : "", sizeof(d->target));
    d->port = (uint16_t)port;
    strlcpy(d->icon, "desktop", sizeof(d->icon));
    if (icon) {
        for (size_t i = 0; i < sizeof(ICONS) / sizeof(ICONS[0]); i++) {
            if (strcmp(icon, ICONS[i]) == 0) strlcpy(d->icon, icon, sizeof(d->icon));
        }
    }
    return NULL;
}

static esp_err_t api_devices_list(httpd_req_t *req)
{
    if (web_guard(req, false) != ESP_OK) return ESP_OK;
    monitor_touch();
    device_t *devs = calloc(CONFIG_WOL_MAX_DEVICES, sizeof(device_t));
    device_status_t *st = calloc(CONFIG_WOL_MAX_DEVICES, sizeof(device_status_t));
    if (!devs || !st) {
        free(devs);
        free(st);
        return web_send_error(req, 500, "no_mem");
    }
    int n = devices_snapshot(devs, st, CONFIG_WOL_MAX_DEVICES);
    uint32_t now = uptime_s();
    cJSON *o = cJSON_CreateObject();
    cJSON *arr = cJSON_AddArrayToObject(o, "devices");
    for (int i = 0; i < n; i++) cJSON_AddItemToArray(arr, device_json(&devs[i], &st[i], now));
    free(devs);
    free(st);
    cJSON_AddNumberToObject(o, "max", CONFIG_WOL_MAX_DEVICES);
    return web_send_json(req, o);
}

static esp_err_t api_devices_create(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    cJSON *body = web_read_json(req);
    if (!body) return web_send_error(req, 400, "Некорректный запрос");
    device_t d = { 0 };
    const char *err = device_from_json(body, &d);
    cJSON_Delete(body);
    if (err) return web_send_error(req, 400, err);
    if (devices_find_by_mac(d.mac) >= 0) return web_send_error(req, 409, "Устройство с таким MAC уже есть");
    if (devices_add(&d) != ESP_OK) return web_send_error(req, 409, "Список устройств заполнен");
    event_log(EVT_INFO, "Добавлено устройство «%s»", d.name);
    device_status_t st = { 0 };
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    cJSON_AddItemToObject(o, "device", device_json(&d, &st, uptime_s()));
    return web_send_json(req, o);
}

/* "/api/devices/12/wake?x" -> id 12, action "wake" */
static bool parse_device_uri(const char *uri, uint16_t *id, char *action, size_t action_len)
{
    const char *p = uri + strlen("/api/devices/");
    char *end;
    long v = strtol(p, &end, 10);
    if (end == p || v <= 0 || v > 65535) return false;
    *id = (uint16_t)v;
    action[0] = '\0';
    if (*end == '/') {
        size_t i = 0;
        end++;
        while (*end && *end != '?' && i < action_len - 1) action[i++] = *end++;
        action[i] = '\0';
    }
    return true;
}

static esp_err_t wake_device(httpd_req_t *req, uint16_t id)
{
    device_t d;
    if (!devices_get(id, &d, NULL)) return web_send_error(req, 404, "Устройство не найдено");
    char err[96];
    esp_err_t e = wol_send(d.mac, d.target, d.port, d.has_secureon ? d.secureon : NULL, err, sizeof(err));
    if (e != ESP_OK) {
        event_log(EVT_ERROR, "Не удалось разбудить «%s»: %s", d.name, err);
        return web_send_error(req, 503, err);
    }
    devices_mark_woken(id);
    char mac[18];
    mac_format(d.mac, mac);
    event_log(EVT_OK, "Magic-пакет отправлен: «%s» (%s)", d.name, mac);
    return web_send_ok(req);
}

static esp_err_t api_device_action(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    uint16_t id;
    char action[16];
    if (!parse_device_uri(req->uri, &id, action, sizeof(action))) return web_send_error(req, 404, "not_found");
    if (strcmp(action, "wake") == 0) return wake_device(req, id);
    return web_send_error(req, 404, "not_found");
}

static esp_err_t api_device_update(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    uint16_t id;
    char action[16];
    if (!parse_device_uri(req->uri, &id, action, sizeof(action)) || action[0]) return web_send_error(req, 404, "not_found");
    device_t d = { 0 };
    if (!devices_get(id, &d, NULL)) return web_send_error(req, 404, "Устройство не найдено");
    cJSON *body = web_read_json(req);
    if (!body) return web_send_error(req, 400, "Некорректный запрос");
    const char *err = device_from_json(body, &d);
    cJSON_Delete(body);
    if (err) return web_send_error(req, 400, err);
    int other = devices_find_by_mac(d.mac);
    if (other >= 0 && other != id) return web_send_error(req, 409, "Устройство с таким MAC уже есть");
    d.id = id;
    if (devices_update(&d) != ESP_OK) return web_send_error(req, 500, "Не удалось сохранить");
    return web_send_ok(req);
}

static esp_err_t api_device_delete(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    uint16_t id;
    char action[16];
    if (!parse_device_uri(req->uri, &id, action, sizeof(action)) || action[0]) return web_send_error(req, 404, "not_found");
    device_t d;
    if (!devices_get(id, &d, NULL)) return web_send_error(req, 404, "Устройство не найдено");
    if (devices_delete(id) != ESP_OK) return web_send_error(req, 500, "Не удалось удалить");
    event_log(EVT_INFO, "Удалено устройство «%s»", d.name);
    return web_send_ok(req);
}

static esp_err_t api_wol(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    cJSON *body = web_read_json(req);
    if (!body) return web_send_error(req, 400, "Некорректный запрос");
    uint8_t mac[6], so[6];
    const char *mac_s = json_str(body, "mac");
    const char *target = json_str(body, "target");
    const char *secureon = json_str(body, "secureon");
    int port = json_int(body, "port", 9);
    const char *err = NULL;
    if (!mac_s || !mac_parse(mac_s, mac) || !mac_is_valid_unicast(mac)) err = "Некорректный MAC-адрес";
    else if (target && target[0] && !valid_host_or_ip(target, DEVICE_TARGET_MAX)) err = "Некорректный адрес назначения";
    else if (port < 1 || port > 65535) err = "Некорректный порт";
    else if (secureon && secureon[0] && !mac_parse(secureon, so)) err = "Некорректный SecureOn";
    if (err) {
        cJSON_Delete(body);
        return web_send_error(req, 400, err);
    }
    char e[96];
    esp_err_t r = wol_send(mac, target, (uint16_t)port, (secureon && secureon[0]) ? so : NULL, e, sizeof(e));
    cJSON_Delete(body);
    char macs[18];
    mac_format(mac, macs);
    if (r != ESP_OK) return web_send_error(req, 503, e);
    int id = devices_find_by_mac(mac);
    if (id >= 0) devices_mark_woken((uint16_t)id);
    event_log(EVT_OK, "Magic-пакет отправлен: %s", macs);
    return web_send_ok(req);
}

/* ------------------------------------------------------------------ scan */

static esp_err_t api_scan_start(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    esp_err_t e = scanner_start();
    if (e == ESP_ERR_INVALID_STATE) {
        return web_send_error(req, 409, scanner_running() ? "Сканирование уже идёт" : "Нет подключения к WiFi");
    }
    if (e != ESP_OK) return web_send_error(req, 500, "Не удалось запустить сканирование");
    return web_send_ok(req);
}

static esp_err_t api_scan_get(httpd_req_t *req)
{
    if (web_guard(req, false) != ESP_OK) return ESP_OK;
    cJSON *o = cJSON_CreateObject();
    scanner_to_json(o);
    return web_send_json(req, o);
}

static esp_err_t api_ts_peers(httpd_req_t *req)
{
    if (web_guard(req, false) != ESP_OK) return ESP_OK;
    cJSON *o = cJSON_CreateObject();
    ts_status_t ts;
    ts_get_status(&ts);
    cJSON_AddStringToObject(o, "state", ts.state);
    cJSON_AddStringToObject(o, "self_ip", ts.vpn_ip);
    cJSON_AddStringToObject(o, "self_name", ts.hostname);
    ts_peers_to_json(cJSON_AddArrayToObject(o, "peers"));
    return web_send_json(req, o);
}

static esp_err_t api_ts_logout(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    ts_logout();
    return web_send_ok(req);
}

static esp_err_t api_wifi_scan(httpd_req_t *req)
{
    /* Allowed without login only during the first setup */
    if (g_settings.admin_set && web_guard(req, false) != ESP_OK) return ESP_OK;
    const int max = 24;
    wifi_ap_record_t *recs = calloc(max, sizeof(wifi_ap_record_t));
    if (!recs) return web_send_error(req, 500, "no_mem");
    int n = wifi_mgr_scan(recs, max);
    if (n < 0) {
        free(recs);
        return web_send_error(req, 503, "Не удалось выполнить поиск сетей, попробуйте ещё раз");
    }
    cJSON *o = cJSON_CreateObject();
    cJSON *arr = cJSON_AddArrayToObject(o, "networks");
    for (int i = 0; i < n; i++) {
        const char *ssid = (const char *)recs[i].ssid;
        if (!ssid[0]) continue;
        bool dup = false;   /* mesh networks: keep the strongest entry per SSID */
        for (int k = 0; k < i; k++) if (strcmp(ssid, (const char *)recs[k].ssid) == 0) dup = true;
        if (dup) continue;
        cJSON *w = cJSON_CreateObject();
        cJSON_AddStringToObject(w, "ssid", ssid);
        cJSON_AddNumberToObject(w, "rssi", recs[i].rssi);
        cJSON_AddNumberToObject(w, "channel", recs[i].primary);
        cJSON_AddBoolToObject(w, "secure", recs[i].authmode != WIFI_AUTH_OPEN);
        cJSON_AddItemToArray(arr, w);
    }
    free(recs);
    return web_send_json(req, o);
}

/* -------------------------------------------------------------- settings */

static esp_err_t api_settings_get(httpd_req_t *req)
{
    if (web_guard(req, false) != ESP_OK) return ESP_OK;
    const settings_t *s = &g_settings;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "hostname", s->hostname);
    cJSON_AddNumberToObject(o, "led_brightness", s->led_brightness);
    cJSON_AddNumberToObject(o, "session_hours", s->session_hours);
    cJSON_AddStringToObject(o, "wifi_ssid", s->wifi_ssid);
    cJSON_AddBoolToObject(o, "wifi_pass_set", s->wifi_pass[0] != '\0');
    cJSON_AddBoolToObject(o, "static_ip", s->static_ip);
    cJSON_AddStringToObject(o, "ip", s->ip);
    cJSON_AddStringToObject(o, "netmask", s->netmask);
    cJSON_AddStringToObject(o, "gateway", s->gateway);
    cJSON_AddStringToObject(o, "dns", s->dns);
    cJSON_AddStringToObject(o, "admin_user", s->admin_user);
    cJSON_AddBoolToObject(o, "ts_enabled", s->ts_enabled);
    cJSON_AddBoolToObject(o, "ts_authkey_set", s->ts_authkey[0] != '\0');
    char hint[20] = "";
    if (s->ts_authkey[0]) snprintf(hint, sizeof(hint), "%.12s…", s->ts_authkey);
    cJSON_AddStringToObject(o, "ts_authkey_hint", hint);
    cJSON_AddStringToObject(o, "ts_hostname", s->ts_hostname);
    cJSON_AddStringToObject(o, "ts_ctrl_host", s->ts_ctrl_host);
    cJSON_AddStringToObject(o, "ts_ctrl_pubkey", s->ts_ctrl_pubkey);
    return web_send_json(req, o);
}

static esp_err_t api_settings_post(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    cJSON *b = web_read_json(req);
    if (!b) return web_send_error(req, 400, "Некорректный запрос");

    const char *hostname = json_str(b, "hostname");
    const char *ssid = json_str(b, "wifi_ssid");
    const char *wpass = json_str(b, "wifi_pass");
    const char *ip = json_str(b, "ip");
    const char *mask = json_str(b, "netmask");
    const char *gw = json_str(b, "gateway");
    const char *dns = json_str(b, "dns");
    const char *tskey = json_str(b, "ts_authkey");
    const char *tshost = json_str(b, "ts_hostname");
    const char *ctrl = json_str(b, "ts_ctrl_host");
    const char *ctrlk = json_str(b, "ts_ctrl_pubkey");
    const char *err = NULL;

    if (hostname && !valid_hostname(hostname)) err = "Имя устройства: строчная латиница, цифры и дефис (до 32)";
    else if (ssid && (!ssid[0] || strlen(ssid) > SETTINGS_SSID_MAX)) err = "Укажите сеть WiFi";
    else if (wpass && !valid_wifi_pass(wpass)) err = "Пароль WiFi: 8–63 символа или пусто";
    else if (!valid_ip_or_empty(ip) || !valid_ip_or_empty(mask) || !valid_ip_or_empty(gw) || !valid_ip_or_empty(dns))
        err = "Некорректный IP-адрес";
    else if (json_bool(b, "static_ip", g_settings.static_ip) && (!(ip && ip[0]) && !g_settings.ip[0]))
        err = "Для статического адреса укажите IP";
    else if (tskey && (strlen(tskey) > SETTINGS_TS_KEY_MAX || !printable(tskey))) err = "Некорректный ключ Tailscale";
    else if (tshost && tshost[0] && !valid_hostname(tshost)) err = "Имя в Tailscale: строчная латиница, цифры и дефис";
    else if (ctrl && ctrl[0] && !valid_host_or_ip(ctrl, SETTINGS_TS_HOST_MAX)) err = "Некорректный адрес сервера управления";
    else if (ctrlk && ctrlk[0] && strlen(ctrlk) != 64) err = "Публичный ключ сервера: 64 hex-символа";
    if (err) {
        cJSON_Delete(b);
        return web_send_error(req, 400, err);
    }

    bool wifi_changed = false, ts_changed = false, host_changed = false;
    settings_lock();
    settings_t *s = &g_settings;
    if (hostname && strcmp(hostname, s->hostname) != 0) {
        strlcpy(s->hostname, hostname, sizeof(s->hostname));
        host_changed = true;
        if (!s->ts_hostname[0]) ts_changed = true;
    }
    if (json_has(b, "led_brightness")) {
        int v = json_int(b, "led_brightness", s->led_brightness);
        s->led_brightness = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        status_led_set_brightness(s->led_brightness);
    }
    if (json_has(b, "session_hours")) {
        int v = json_int(b, "session_hours", s->session_hours);
        s->session_hours = (uint16_t)(v < 1 ? 1 : v > 24 * 365 ? 24 * 365 : v);
    }
    if (ssid && strcmp(ssid, s->wifi_ssid) != 0) {
        strlcpy(s->wifi_ssid, ssid, sizeof(s->wifi_ssid));
        wifi_changed = true;
    }
    if (wpass && strcmp(wpass, s->wifi_pass) != 0) {
        strlcpy(s->wifi_pass, wpass, sizeof(s->wifi_pass));
        wifi_changed = true;
    }
    if (json_has(b, "static_ip")) {
        bool st = json_bool(b, "static_ip", s->static_ip);
        if (st != s->static_ip) wifi_changed = true;
        s->static_ip = st;
    }
#define UPD(field, val) do { if ((val) && strcmp((val), s->field) != 0) { strlcpy(s->field, (val), sizeof(s->field)); wifi_changed |= s->static_ip; } } while (0)
    UPD(ip, ip);
    UPD(netmask, mask);
    UPD(gateway, gw);
    UPD(dns, dns);
#undef UPD
    if (json_has(b, "ts_enabled")) {
        bool en = json_bool(b, "ts_enabled", s->ts_enabled);
        if (en != s->ts_enabled) ts_changed = true;
        s->ts_enabled = en;
    }
#define TS_UPD(field, val) do { if ((val) && strcmp((val), s->field) != 0) { strlcpy(s->field, (val), sizeof(s->field)); ts_changed = true; } } while (0)
    TS_UPD(ts_authkey, tskey);
    TS_UPD(ts_hostname, tshost);
    TS_UPD(ts_ctrl_host, ctrl);
    TS_UPD(ts_ctrl_pubkey, ctrlk);
#undef TS_UPD
    esp_err_t e = settings_save();
    settings_unlock();
    cJSON_Delete(b);
    if (e != ESP_OK) return web_send_error(req, 500, "Не удалось сохранить настройки");

    if (host_changed) {
        wifi_mgr_set_hostname(g_settings.hostname);
        mdns_hostname_set(g_settings.hostname);
    }
    if (wifi_changed) {
        event_log(EVT_INFO, "Настройки WiFi изменены, переподключение");
        wifi_mgr_reconnect();
    }
    if (ts_changed) {
        event_log(EVT_INFO, "Настройки Tailscale изменены, перезапуск клиента");
        ts_restart();
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    cJSON_AddBoolToObject(o, "wifi_reconnect", wifi_changed);
    cJSON_AddBoolToObject(o, "ts_restart", ts_changed);
    return web_send_json(req, o);
}

static esp_err_t api_password(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    cJSON *b = web_read_json(req);
    if (!b) return web_send_error(req, 400, "Некорректный запрос");
    const char *cur = json_str(b, "current");
    const char *nw = json_str(b, "new");
    const char *user = json_str(b, "username");
    if (!user || !user[0]) user = g_settings.admin_user;
    const char *err = NULL;
    char user_copy[SETTINGS_USER_MAX + 1];
    strlcpy(user_copy, user, sizeof(user_copy));
    if (!auth_check_credentials(g_settings.admin_user, cur)) err = "Текущий пароль неверен";
    else if (!valid_username(user_copy)) err = "Некорректное имя пользователя";
    else if (!valid_password(nw)) err = "Новый пароль должен быть от 8 до 63 символов";
    if (err) {
        cJSON_Delete(b);
        return web_send_error(req, 400, err);
    }
    esp_err_t e = auth_set_credentials(user_copy, nw);
    cJSON_Delete(b);
    if (e != ESP_OK) return web_send_error(req, 500, "Не удалось сохранить");
    auth_session_destroy_all();
    char cookie[160];
    set_session_cookie(req, true, cookie, sizeof(cookie));
    event_log(EVT_OK, "Пароль администратора изменён");
    return web_send_ok(req);
}

/* ---------------------------------------------------------------- system */

static esp_err_t api_reboot(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    event_log(EVT_WARN, "Перезагрузка по запросу");
    web_schedule_restart(1000, false);
    return web_send_ok(req);
}

static esp_err_t api_factory_reset(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    cJSON *b = web_read_json(req);
    const char *pw = b ? json_str(b, "password") : NULL;
    bool ok = auth_check_credentials(g_settings.admin_user, pw);
    cJSON_Delete(b);
    if (!ok) return web_send_error(req, 400, "Пароль неверен");
    web_schedule_restart(1000, true);
    return web_send_ok(req);
}

static esp_err_t api_log(httpd_req_t *req)
{
    if (web_guard(req, false) != ESP_OK) return ESP_OK;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "now", uptime_s());
    cJSON_AddNumberToObject(o, "time", (double)wall_time());
    event_log_to_json(cJSON_AddArrayToObject(o, "entries"));
    return web_send_json(req, o);
}

static esp_err_t api_ota(httpd_req_t *req)
{
    if (web_guard(req, true) != ESP_OK) return ESP_OK;
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) return web_send_error(req, 500, "Нет раздела для обновления");
    if (req->content_len < sizeof(esp_image_header_t) || req->content_len > part->size) {
        return web_send_error(req, 413, "Неверный размер файла прошивки");
    }
    char *buf = malloc(4096);
    if (!buf) return web_send_error(req, 500, "no_mem");

    esp_ota_handle_t ota = 0;
    size_t received = 0;
    const char *err = NULL;
    bool begun = false;
    while (received < req->content_len) {
        int r = httpd_req_recv(req, buf, 4096);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) { err = "Передача прервана"; break; }
        if (!begun) {
            const esp_image_header_t *hdr = (const esp_image_header_t *)buf;
            if (r < (int)sizeof(*hdr) || hdr->magic != ESP_IMAGE_HEADER_MAGIC || hdr->chip_id != ESP_CHIP_ID_ESP32S3) {
                err = "Это не прошивка для ESP32-S3";
                break;
            }
            if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) { err = "Ошибка записи во флеш"; break; }
            begun = true;
            event_log(EVT_WARN, "Загрузка новой прошивки (%u байт)", (unsigned)req->content_len);
        }
        if (esp_ota_write(ota, buf, r) != ESP_OK) { err = "Ошибка записи во флеш"; break; }
        received += r;
    }
    free(buf);
    if (!err && esp_ota_end(ota) != ESP_OK) err = "Прошивка повреждена (проверка не пройдена)";
    else if (err && begun) esp_ota_abort(ota);
    if (!err && esp_ota_set_boot_partition(part) != ESP_OK) err = "Не удалось выбрать раздел загрузки";
    if (err) {
        event_log(EVT_ERROR, "Обновление прошивки: %s", err);
        return web_send_error(req, 400, err);
    }
    event_log(EVT_OK, "Прошивка обновлена, перезагрузка");
    web_schedule_restart(1500, false);
    return web_send_ok(req);
}

/* ---------------------------------------------------------- registration */

esp_err_t web_api_register(httpd_handle_t server)
{
    const httpd_uri_t routes[] = {
        { .uri = "/api/session",          .method = HTTP_GET,    .handler = api_session },
        { .uri = "/api/login",            .method = HTTP_POST,   .handler = api_login },
        { .uri = "/api/logout",           .method = HTTP_POST,   .handler = api_logout },
        { .uri = "/api/setup",            .method = HTTP_POST,   .handler = api_setup },
        { .uri = "/api/status",           .method = HTTP_GET,    .handler = api_status },
        { .uri = "/api/devices",          .method = HTTP_GET,    .handler = api_devices_list },
        { .uri = "/api/devices",          .method = HTTP_POST,   .handler = api_devices_create },
        { .uri = "/api/devices/*",        .method = HTTP_POST,   .handler = api_device_action },
        { .uri = "/api/devices/*",        .method = HTTP_PUT,    .handler = api_device_update },
        { .uri = "/api/devices/*",        .method = HTTP_DELETE, .handler = api_device_delete },
        { .uri = "/api/wol",              .method = HTTP_POST,   .handler = api_wol },
        { .uri = "/api/scan",             .method = HTTP_POST,   .handler = api_scan_start },
        { .uri = "/api/scan",             .method = HTTP_GET,    .handler = api_scan_get },
        { .uri = "/api/tailscale/peers",  .method = HTTP_GET,    .handler = api_ts_peers },
        { .uri = "/api/tailscale/logout", .method = HTTP_POST,   .handler = api_ts_logout },
        { .uri = "/api/wifi/scan",        .method = HTTP_GET,    .handler = api_wifi_scan },
        { .uri = "/api/settings",         .method = HTTP_GET,    .handler = api_settings_get },
        { .uri = "/api/settings",         .method = HTTP_POST,   .handler = api_settings_post },
        { .uri = "/api/password",         .method = HTTP_POST,   .handler = api_password },
        { .uri = "/api/reboot",           .method = HTTP_POST,   .handler = api_reboot },
        { .uri = "/api/factory-reset",    .method = HTTP_POST,   .handler = api_factory_reset },
        { .uri = "/api/log",              .method = HTTP_GET,    .handler = api_log },
        { .uri = "/api/ota",              .method = HTTP_POST,   .handler = api_ota },
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        esp_err_t e = httpd_register_uri_handler(server, &routes[i]);
        if (e != ESP_OK) ESP_LOGE(TAG, "register %s: %s", routes[i].uri, esp_err_to_name(e));
    }
    return ESP_OK;
}
