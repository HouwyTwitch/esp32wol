#include "event_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define LOG_SIZE 64
#define MSG_LEN  120

typedef struct {
    uint32_t uptime;
    int64_t wall;
    uint8_t level;
    char msg[MSG_LEN];
} entry_t;

static const char *TAG = "evt";
static entry_t s_log[LOG_SIZE];
static size_t s_head;   /* next slot */
static size_t s_count;
static SemaphoreHandle_t s_lock;

uint32_t uptime_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

int64_t wall_time(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    /* Anything before 2024 means the clock has not been set yet */
    return tv.tv_sec > 1704067200 ? (int64_t)tv.tv_sec : 0;
}

void event_log_init(void)
{
    s_lock = xSemaphoreCreateMutex();
}

void event_log(evt_level_t level, const char *fmt, ...)
{
    entry_t e = { .uptime = uptime_s(), .wall = wall_time(), .level = (uint8_t)level };
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e.msg, sizeof(e.msg), fmt, ap);
    va_end(ap);

    if (level == EVT_ERROR) ESP_LOGE(TAG, "%s", e.msg);
    else if (level == EVT_WARN) ESP_LOGW(TAG, "%s", e.msg);
    else ESP_LOGI(TAG, "%s", e.msg);

    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_log[s_head] = e;
    s_head = (s_head + 1) % LOG_SIZE;
    if (s_count < LOG_SIZE) s_count++;
    xSemaphoreGive(s_lock);
}

void event_log_to_json(cJSON *array)
{
    static const char *const levels[] = { "info", "ok", "warn", "error" };
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (size_t i = 0; i < s_count; i++) {
        const entry_t *e = &s_log[(s_head + LOG_SIZE - 1 - i) % LOG_SIZE];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "t", e->uptime);
        cJSON_AddNumberToObject(o, "wall", (double)e->wall);
        cJSON_AddStringToObject(o, "level", levels[e->level & 3]);
        cJSON_AddStringToObject(o, "msg", e->msg);
        cJSON_AddItemToArray(array, o);
    }
    xSemaphoreGive(s_lock);
}
