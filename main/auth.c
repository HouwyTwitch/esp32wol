#include "auth.h"

#include <string.h>
#include "esp_log.h"
#include "esp_random.h"
#include "event_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "mbedtls/md.h"
#include "mbedtls/pkcs5.h"
#include "sdkconfig.h"
#include "settings.h"

static const char *TAG = "auth";

#define MAX_SESSIONS   8
#define SHORT_TTL_S    (12 * 3600)   /* without "remember me": 12 h of inactivity */
#define MAX_THROTTLE   8

typedef struct {
    bool used;
    bool remember;
    uint8_t token[32];
    uint32_t created;
    uint32_t last_used;
} session_t;

typedef struct {
    uint32_t ip;
    uint8_t failures;
    uint32_t blocked_until;
    uint32_t last;
} throttle_t;

static session_t s_sessions[MAX_SESSIONS];
static throttle_t s_throttle[MAX_THROTTLE];
static SemaphoreHandle_t s_lock;

static bool ct_equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i];
    return d == 0;
}

static bool hex_decode(const char *hex, uint8_t *out, size_t n)
{
    if (!hex || strlen(hex) != n * 2) return false;
    for (size_t i = 0; i < n; i++) {
        uint8_t v = 0;
        for (int k = 0; k < 2; k++) {
            char c = hex[2 * i + k];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return false;
        }
        out[i] = v;
    }
    return true;
}

static void hash_password(const char *pw, const uint8_t salt[16], uint32_t iter, uint8_t out[32])
{
    mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const unsigned char *)pw, strlen(pw),
                                  salt, 16, iter, 32, out);
}

void auth_init(void)
{
    s_lock = xSemaphoreCreateMutex();
}

esp_err_t auth_set_credentials(const char *user, const char *password)
{
    uint8_t salt[16], hash[32];
    esp_fill_random(salt, sizeof(salt));
    uint32_t iter = CONFIG_WOL_PBKDF2_ITERATIONS;
    hash_password(password, salt, iter, hash);

    settings_lock();
    strlcpy(g_settings.admin_user, user, sizeof(g_settings.admin_user));
    memcpy(g_settings.pw_salt, salt, sizeof(salt));
    memcpy(g_settings.pw_hash, hash, sizeof(hash));
    g_settings.pw_iter = iter;
    g_settings.admin_set = true;
    strlcpy(g_settings.ap_psk, password, sizeof(g_settings.ap_psk));
    esp_err_t err = settings_save();
    settings_unlock();
    return err;
}

bool auth_check_credentials(const char *user, const char *password)
{
    if (!g_settings.admin_set || !user || !password) return false;
    uint8_t hash[32];
    hash_password(password, g_settings.pw_salt, g_settings.pw_iter ? g_settings.pw_iter : CONFIG_WOL_PBKDF2_ITERATIONS, hash);
    bool user_ok = strcmp(user, g_settings.admin_user) == 0;
    bool pw_ok = ct_equal(hash, g_settings.pw_hash, sizeof(hash));
    return user_ok && pw_ok;
}

/* ---------------------------------------------------------------- sessions */

static uint32_t session_max_age(const session_t *s)
{
    return s->remember ? (uint32_t)g_settings.session_hours * 3600u : SHORT_TTL_S;
}

static bool session_expired(const session_t *s, uint32_t now)
{
    if (s->remember) return now - s->created > session_max_age(s);
    return now - s->last_used > SHORT_TTL_S;
}

uint32_t auth_session_create(bool remember, char token[AUTH_TOKEN_LEN + 1])
{
    uint32_t now = uptime_s();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int slot = -1;
    uint32_t oldest = UINT32_MAX;
    for (int i = 0; i < MAX_SESSIONS; i++) {
        session_t *s = &s_sessions[i];
        if (!s->used || session_expired(s, now)) { slot = i; break; }
        if (s->last_used < oldest) { oldest = s->last_used; slot = i; }
    }
    session_t *s = &s_sessions[slot];
    memset(s, 0, sizeof(*s));
    s->used = true;
    s->remember = remember;
    s->created = now;
    s->last_used = now;
    esp_fill_random(s->token, sizeof(s->token));
    for (int i = 0; i < 32; i++) sprintf(token + 2 * i, "%02x", s->token[i]);
    uint32_t age = session_max_age(s);
    xSemaphoreGive(s_lock);
    return age;
}

static session_t *find_session(const char *token)
{
    uint8_t raw[32];
    if (!hex_decode(token, raw, sizeof(raw))) return NULL;
    uint32_t now = uptime_s();
    for (int i = 0; i < MAX_SESSIONS; i++) {
        session_t *s = &s_sessions[i];
        if (s->used && ct_equal(s->token, raw, sizeof(raw))) {
            if (session_expired(s, now)) {
                s->used = false;
                return NULL;
            }
            return s;
        }
    }
    return NULL;
}

bool auth_session_valid(const char *token)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    session_t *s = find_session(token);
    if (s) s->last_used = uptime_s();
    xSemaphoreGive(s_lock);
    return s != NULL;
}

void auth_session_destroy(const char *token)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    session_t *s = find_session(token);
    if (s) memset(s, 0, sizeof(*s));
    xSemaphoreGive(s_lock);
}

void auth_session_destroy_all(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memset(s_sessions, 0, sizeof(s_sessions));
    xSemaphoreGive(s_lock);
}

/* ---------------------------------------------------------------- throttle */

static throttle_t *throttle_slot(uint32_t ip, bool create)
{
    throttle_t *oldest = &s_throttle[0];
    for (int i = 0; i < MAX_THROTTLE; i++) {
        if (s_throttle[i].ip == ip && s_throttle[i].last) return &s_throttle[i];
        if (s_throttle[i].last < oldest->last) oldest = &s_throttle[i];
    }
    if (!create) return NULL;
    memset(oldest, 0, sizeof(*oldest));
    oldest->ip = ip;
    return oldest;
}

uint32_t auth_throttle_check(uint32_t ip)
{
    uint32_t now = uptime_s(), wait = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    throttle_t *t = throttle_slot(ip, false);
    if (t && t->blocked_until > now) wait = t->blocked_until - now;
    xSemaphoreGive(s_lock);
    return wait;
}

void auth_throttle_fail(uint32_t ip)
{
    uint32_t now = uptime_s();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    throttle_t *t = throttle_slot(ip, true);
    if (now - t->last > 3600) t->failures = 0;   /* forget after an hour */
    t->last = now ? now : 1;
    if (t->failures < 255) t->failures++;
    if (t->failures >= 5) {
        /* 30 s, 60 s, 120 s ... capped at 15 minutes */
        uint32_t shift = t->failures - 5 > 5 ? 5 : t->failures - 5;
        uint32_t delay = 30u << shift;
        if (delay > 900) delay = 900;
        t->blocked_until = now + delay;
    }
    uint8_t failures = t->failures;
    xSemaphoreGive(s_lock);
    if (failures >= 5) {
        event_log(EVT_WARN, "Много неудачных попыток входа, вход временно заблокирован");
    }
    ESP_LOGW(TAG, "Login failed (%u attempts)", failures);
}

void auth_throttle_success(uint32_t ip)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    throttle_t *t = throttle_slot(ip, false);
    if (t) memset(t, 0, sizeof(*t));
    xSemaphoreGive(s_lock);
}
