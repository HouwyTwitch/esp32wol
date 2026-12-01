#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define AUTH_TOKEN_LEN 64   /* hex characters */

void auth_init(void);
/** Set the administrator account (hashes the password, updates the recovery AP key). */
esp_err_t auth_set_credentials(const char *user, const char *password);
bool auth_check_credentials(const char *user, const char *password);

/** Create a session; token receives AUTH_TOKEN_LEN hex chars + NUL. Returns max-age in seconds. */
uint32_t auth_session_create(bool remember, char token[AUTH_TOKEN_LEN + 1]);
bool auth_session_valid(const char *token);
void auth_session_destroy(const char *token);
void auth_session_destroy_all(void);

/** Login throttling per client address (network order). Returns seconds to wait, 0 = allowed. */
uint32_t auth_throttle_check(uint32_t ip);
void auth_throttle_fail(uint32_t ip);
void auth_throttle_success(uint32_t ip);
