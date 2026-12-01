#pragma once

#include <stdint.h>
#include <stddef.h>
#include "cJSON.h"

typedef enum {
    EVT_INFO = 0,
    EVT_OK,
    EVT_WARN,
    EVT_ERROR,
} evt_level_t;

void event_log_init(void);
/** Add a line to the in-memory activity log (printf-style). */
void event_log(evt_level_t level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/** Append the log (newest first) to a JSON array. */
void event_log_to_json(cJSON *array);
/** Seconds since boot. */
uint32_t uptime_s(void);
/** Unix time if SNTP has synchronised the clock, else 0. */
int64_t wall_time(void);
