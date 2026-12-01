#include "web_server.h"

#include <string.h>
#include "auth.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "settings.h"
#include "web_internal.h"
#include "wifi_mgr.h"

static const char *TAG = "web";

#define MAX_JSON_BODY 4096

/* Web UI, gzip-compressed at build time (see main/CMakeLists.txt) */
extern const uint8_t index_html_gz_start[] asm("_binary_index_html_gz_start");
extern const uint8_t index_html_gz_end[] asm("_binary_index_html_gz_end");
extern const uint8_t app_js_gz_start[] asm("_binary_app_js_gz_start");
extern const uint8_t app_js_gz_end[] asm("_binary_app_js_gz_end");
extern const uint8_t app_css_gz_start[] asm("_binary_app_css_gz_start");
extern const uint8_t app_css_gz_end[] asm("_binary_app_css_gz_end");
extern const uint8_t favicon_svg_gz_start[] asm("_binary_favicon_svg_gz_start");
extern const uint8_t favicon_svg_gz_end[] asm("_binary_favicon_svg_gz_end");

typedef struct {
    const char *uri;
    const char *type;
    const uint8_t *start;
    const uint8_t *end;
} asset_t;

static const asset_t s_assets[] = {
    { "/", "text/html; charset=utf-8", index_html_gz_start, index_html_gz_end },
    { "/app.js", "text/javascript; charset=utf-8", app_js_gz_start, app_js_gz_end },
    { "/app.css", "text/css; charset=utf-8", app_css_gz_start, app_css_gz_end },
    { "/favicon.svg", "image/svg+xml", favicon_svg_gz_start, favicon_svg_gz_end },
};

static char s_etag[24];

/* ------------------------------------------------------------------ helpers */

void web_set_security_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
}

static const char *status_line(int status)
{
    switch (status) {
    case 200: return "200 OK";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 409: return "409 Conflict";
    case 413: return "413 Payload Too Large";
    case 429: return "429 Too Many Requests";
    case 503: return "503 Service Unavailable";
    default:  return "500 Internal Server Error";
    }
}

esp_err_t web_send_json(httpd_req_t *req, cJSON *obj)
{
    char *txt = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);
    if (!txt) return httpd_resp_send_500(req);
    web_set_security_headers(req);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_send(req, txt, HTTPD_RESP_USE_STRLEN);
    cJSON_free(txt);
    return err;
}

esp_err_t web_send_ok(httpd_req_t *req)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    return web_send_json(req, o);
}

esp_err_t web_send_error(httpd_req_t *req, int status, const char *msg)
{
    httpd_resp_set_status(req, status_line(status));
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", false);
    cJSON_AddStringToObject(o, "error", msg);
    return web_send_json(req, o);
}

cJSON *web_read_json(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > MAX_JSON_BODY) return NULL;
    char *buf = malloc(req->content_len + 1);
    if (!buf) return NULL;
    size_t got = 0;
    while (got < req->content_len) {
        int r = httpd_req_recv(req, buf + got, req->content_len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) {
            free(buf);
            return NULL;
        }
        got += r;
    }
    buf[got] = '\0';
    cJSON *json = cJSON_Parse(buf);
    free(buf);
    if (json && !cJSON_IsObject(json)) {
        cJSON_Delete(json);
        return NULL;
    }
    return json;
}

bool web_client_ip(httpd_req_t *req, uint32_t *ip)
{
    struct sockaddr_storage ss;
    socklen_t len = sizeof(ss);
    if (getpeername(httpd_req_to_sockfd(req), (struct sockaddr *)&ss, &len) != 0) return false;
    if (ss.ss_family == AF_INET) {
        *ip = ((struct sockaddr_in *)&ss)->sin_addr.s_addr;
        return true;
    }
#if CONFIG_LWIP_IPV6
    if (ss.ss_family == AF_INET6) {
        struct sockaddr_in6 *a6 = (struct sockaddr_in6 *)&ss;
        memcpy(ip, &a6->sin6_addr.un.u32_addr[3], 4);   /* IPv4-mapped or last 32 bits */
        return true;
    }
#endif
    return false;
}

bool web_is_authenticated(httpd_req_t *req)
{
    char token[AUTH_TOKEN_LEN + 8];
    size_t len = sizeof(token);
    if (httpd_req_get_cookie_val(req, SESSION_COOKIE, token, &len) != ESP_OK) return false;
    return auth_session_valid(token);
}

bool web_has_csrf_header(httpd_req_t *req)
{
    char v[8];
    return httpd_req_get_hdr_value_str(req, CSRF_HEADER, v, sizeof(v)) == ESP_OK && strcmp(v, CSRF_VALUE) == 0;
}

esp_err_t web_guard(httpd_req_t *req, bool mutating)
{
    if (!g_settings.admin_set) {
        web_send_error(req, 403, "setup_required");
        return ESP_FAIL;
    }
    if (!web_is_authenticated(req)) {
        web_send_error(req, 401, "unauthorized");
        return ESP_FAIL;
    }
    /* A custom header cannot be sent cross-site without a CORS preflight,
     * which this server never allows: blocks CSRF. */
    if (mutating && !web_has_csrf_header(req)) {
        web_send_error(req, 403, "csrf");
        return ESP_FAIL;
    }
    return ESP_OK;
}

static void restart_task(void *arg)
{
    uint32_t packed = (uint32_t)(uintptr_t)arg;
    vTaskDelay(pdMS_TO_TICKS(packed & 0x7FFFFFFF));
    if (packed & 0x80000000u) settings_factory_reset();
    esp_restart();
}

void web_schedule_restart(uint32_t ms, bool factory_reset)
{
    static bool scheduled;
    if (scheduled) return;
    scheduled = true;
    uint32_t packed = (ms & 0x7FFFFFFF) | (factory_reset ? 0x80000000u : 0);
    xTaskCreate(restart_task, "restart", 4096, (void *)(uintptr_t)packed, 5, NULL);
}

/* ------------------------------------------------------------------- static */

static esp_err_t send_asset(httpd_req_t *req, const asset_t *a)
{
    char inm[32];
    web_set_security_headers(req);
    httpd_resp_set_hdr(req, "ETag", s_etag);
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    if (httpd_req_get_hdr_value_str(req, "If-None-Match", inm, sizeof(inm)) == ESP_OK && strcmp(inm, s_etag) == 0) {
        httpd_resp_set_status(req, "304 Not Modified");
        return httpd_resp_send(req, NULL, 0);
    }
    if (a->uri[1] == '\0') {
        httpd_resp_set_hdr(req, "Content-Security-Policy",
                           "default-src 'self'; img-src 'self' data:; style-src 'self'; script-src 'self'; "
                           "connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'");
    }
    httpd_resp_set_type(req, a->type);
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    return httpd_resp_send(req, (const char *)a->start, a->end - a->start);
}

static esp_err_t static_handler(httpd_req_t *req)
{
    return send_asset(req, (const asset_t *)req->user_ctx);
}

/* Unknown URL: captive portal redirect, JSON 404 for the API, otherwise the
 * single-page app (it has client-side routes). */
static esp_err_t not_found_handler(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    if (strncmp(req->uri, "/api/", 5) == 0) return web_send_error(req, 404, "not_found");

    char host[64] = "";
    httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host));
    wifi_status_t ws;
    wifi_mgr_get_status(&ws);
    bool host_is_ours = (ws.ap_ip[0] && strcmp(host, ws.ap_ip) == 0) || (ws.ip[0] && strcmp(host, ws.ip) == 0);
    if (ws.ap_active && !host_is_ours) {
        static char location[40];
        snprintf(location, sizeof(location), "http://%s/", ws.ap_ip[0] ? ws.ap_ip : "192.168.4.1");
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", location);
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, NULL, 0);
    }
    return send_asset(req, &s_assets[0]);
}

esp_err_t web_server_start(void)
{
    char sha[17];
    esp_app_get_elf_sha256(sha, sizeof(sha));
    snprintf(s_etag, sizeof(s_etag), "\"%s\"", sha);

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_uri_handlers = 40;
    cfg.max_open_sockets = 7;
    cfg.stack_size = 10240;
    cfg.lru_purge_enable = true;
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.recv_wait_timeout = 15;
    cfg.send_wait_timeout = 15;

    httpd_handle_t server = NULL;
    esp_err_t err = httpd_start(&server, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start: %s", esp_err_to_name(err));
        return err;
    }

    for (size_t i = 0; i < sizeof(s_assets) / sizeof(s_assets[0]); i++) {
        httpd_uri_t u = { .uri = s_assets[i].uri, .method = HTTP_GET, .handler = static_handler,
                          .user_ctx = (void *)&s_assets[i] };
        httpd_register_uri_handler(server, &u);
    }
    web_api_register(server);
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, not_found_handler);
    ESP_LOGI(TAG, "HTTP server on port %d", cfg.server_port);
    return ESP_OK;
}
