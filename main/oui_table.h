#pragma once
#include <stdint.h>

/** Vendor name for a MAC address (common home/office vendors only), or NULL. */
const char *oui_lookup(const uint8_t mac[6]);
