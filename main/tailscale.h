#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"

typedef struct {
    bool enabled;
    const char *state;          /* "disabled", "connecting", "connected", ... */
    char vpn_ip[16];
    char hostname[33];
    int peer_count;
    char auth_url[256];         /* interactive login link, if pending */
    char ctrl_host[64];
} ts_status_t;

void ts_init(void);
/** Station got / lost its IP. */
void ts_network_changed(bool up);
/** Apply new Tailscale settings (stops and restarts the client in the background). */
void ts_restart(void);
void ts_get_status(ts_status_t *st);
bool ts_connected(void);
bool ts_attention(void);   /* needs login or the key was rejected */
/** Tailnet peers as JSON objects appended to `array`. */
void ts_peers_to_json(cJSON *array);
/** Forget the node key (the device registers again as a new node). */
void ts_logout(void);
