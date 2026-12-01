#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"
#include "esp_http_server.h"

#define SESSION_COOKIE "wol_sid"
#define CSRF_HEADER    "X-Requested-With"
#define CSRF_VALUE     "wol"

/* web_server.c */
cJSON *web_read_json(httpd_req_t *req);
esp_err_t web_send_json(httpd_req_t *req, cJSON *obj);
esp_err_t web_send_ok(httpd_req_t *req);
esp_err_t web_send_error(httpd_req_t *req, int status, const char *msg);
bool web_client_ip(httpd_req_t *req, uint32_t *ip);
bool web_is_authenticated(httpd_req_t *req);
/** ESP_OK if the request may proceed; otherwise an error was sent. */
esp_err_t web_guard(httpd_req_t *req, bool mutating);
bool web_has_csrf_header(httpd_req_t *req);
void web_set_security_headers(httpd_req_t *req);
/** Restart the chip after `ms` (lets the HTTP response go out first). */
void web_schedule_restart(uint32_t ms, bool factory_reset);

/* web_api.c */
esp_err_t web_api_register(httpd_handle_t server);
