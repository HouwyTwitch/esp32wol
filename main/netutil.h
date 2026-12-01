#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* IPv4 addresses are in network byte order (as in lwIP's ip4_addr_t.addr). */

bool mac_parse(const char *str, uint8_t mac[6]);
void mac_format(const uint8_t mac[6], char out[18]);
bool mac_is_valid_unicast(const uint8_t mac[6]);

bool ip_parse(const char *str, uint32_t *addr);
void ip_format(uint32_t addr, char out[16]);
/** Resolve a dotted IPv4 address or a host name. */
bool ip_resolve(const char *host, uint32_t *addr);

/** ICMP echo. Returns true and the round-trip time on reply. */
bool net_ping(uint32_t addr, uint32_t timeout_ms, uint32_t *rtt_ms);
/** Is the host up? ICMP first, then TCP connects to common ports (an RST counts as alive). */
bool net_host_alive(uint32_t addr, uint32_t *rtt_ms);

/** Send ARP requests for `n` addresses on the station interface. */
void net_arp_request(const uint32_t *addrs, size_t n);
typedef void (*arp_entry_cb_t)(uint32_t addr, const uint8_t mac[6], void *ctx);
/** Walk the station's ARP cache (stable entries only). */
void net_arp_foreach(arp_entry_cb_t cb, void *ctx);
/** Look an address up in the ARP cache. */
bool net_arp_lookup(uint32_t addr, uint8_t mac[6]);
