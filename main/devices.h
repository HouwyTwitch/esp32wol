#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "sdkconfig.h"

#define DEVICE_NAME_MAX   47
#define DEVICE_TARGET_MAX 63

typedef struct {
    uint16_t id;
    uint16_t port;                      /* WOL UDP port, 0 = 9 */
    char name[DEVICE_NAME_MAX + 1];
    uint8_t mac[6];
    bool has_secureon;
    uint8_t secureon[6];
    char ip[16];                        /* optional: used for the online check */
    char target[DEVICE_TARGET_MAX + 1]; /* optional: broadcast address / host */
    char icon[12];                      /* UI icon key */
} device_t;

typedef enum { DEV_UNKNOWN = 0, DEV_ONLINE, DEV_OFFLINE } dev_state_t;

typedef struct {
    dev_state_t state;
    uint32_t rtt_ms;
    uint32_t last_seen;                 /* uptime s, 0 = never */
    uint32_t last_check;
    uint32_t last_wake;                 /* uptime s, 0 = never */
    int64_t last_wake_wall;             /* unix time, 0 = unknown */
    uint32_t fast_until;                /* poll often until then (after a wake) */
    char seen_ip[16];                   /* address used by the last check */
} device_status_t;

esp_err_t devices_init(void);
/** Copy all devices (and their status) out; returns the count. */
int devices_snapshot(device_t *out, device_status_t *status, int max);
bool devices_get(uint16_t id, device_t *out, device_status_t *status);
/** Validates and stores; assigns dev->id. */
esp_err_t devices_add(device_t *dev);
esp_err_t devices_update(const device_t *dev);
esp_err_t devices_delete(uint16_t id);
/** id of the device with this MAC, or -1. */
int devices_find_by_mac(const uint8_t mac[6]);
void devices_set_status(uint16_t id, bool alive, uint32_t rtt_ms, const char *ip);
void devices_mark_woken(uint16_t id);
