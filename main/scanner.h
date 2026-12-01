#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"
#include "esp_err.h"

void scanner_init(void);
/** Start an ARP sweep of the station subnet in the background. */
esp_err_t scanner_start(void);
bool scanner_running(void);
/** Fill `obj` with the scan state and results. */
void scanner_to_json(cJSON *obj);
/** Find the IPv4 address (network order) of a MAC seen by the last scan. */
bool scanner_lookup_mac(const uint8_t mac[6], uint32_t *addr);
