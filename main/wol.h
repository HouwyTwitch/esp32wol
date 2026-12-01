#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/**
 * Send a Wake-on-LAN magic packet (sent 3 times).
 *
 * @param mac       target MAC address
 * @param target    destination host/IP (directed broadcast, remote router, ...);
 *                  NULL or "" = 255.255.255.255 and the station subnet broadcast
 * @param port      UDP port (0 = 9)
 * @param secureon  6-byte SecureOn password or NULL
 * @param err       receives a human readable error (may be NULL)
 */
esp_err_t wol_send(const uint8_t mac[6], const char *target, uint16_t port,
                   const uint8_t *secureon, char *err, size_t err_len);
