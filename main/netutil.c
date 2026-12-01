#include "netutil.h"

#include <ctype.h>
#include <errno.h>
#include <string.h>
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "lwip/etharp.h"
#include "lwip/inet.h"
#include "lwip/inet_chksum.h"
#include "lwip/netdb.h"
#include "lwip/priv/tcpip_priv.h"
#include "lwip/prot/icmp.h"
#include "lwip/sockets.h"
#include "wifi_mgr.h"

/* ---------------------------------------------------------------- MAC / IP */

bool mac_parse(const char *str, uint8_t mac[6])
{
    char hex[13];
    int n = 0;
    for (const char *p = str; *p; p++) {
        if (isxdigit((unsigned char)*p)) {
            if (n >= 12) return false;
            hex[n++] = *p;
        } else if (*p != ':' && *p != '-' && *p != '.' && *p != ' ') {
            return false;
        }
    }
    if (n != 12) return false;
    hex[12] = '\0';
    for (int i = 0; i < 6; i++) {
        char b[3] = { hex[2 * i], hex[2 * i + 1], 0 };
        mac[i] = (uint8_t)strtoul(b, NULL, 16);
    }
    return true;
}

void mac_format(const uint8_t mac[6], char out[18])
{
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

bool mac_is_valid_unicast(const uint8_t mac[6])
{
    static const uint8_t zero[6] = { 0 };
    return !(mac[0] & 0x01) && memcmp(mac, zero, 6) != 0;
}

bool ip_parse(const char *str, uint32_t *addr)
{
    struct in_addr a;
    if (!str || !inet_aton(str, &a)) return false;
    *addr = a.s_addr;
    return true;
}

void ip_format(uint32_t addr, char out[16])
{
    struct in_addr a = { .s_addr = addr };
    inet_ntoa_r(a, out, 16);
}

bool ip_resolve(const char *host, uint32_t *addr)
{
    if (ip_parse(host, addr)) return true;
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_DGRAM };
    struct addrinfo *res = NULL;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) return false;
    *addr = ((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(res);
    return true;
}

/* -------------------------------------------------------------------- ICMP */

bool net_ping(uint32_t addr, uint32_t timeout_ms, uint32_t *rtt_ms)
{
    static uint16_t s_seq;
    int s = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (s < 0) return false;

    struct {
        struct icmp_echo_hdr hdr;
        uint8_t payload[24];
    } pkt;
    memset(&pkt, 0, sizeof(pkt));
    uint16_t id = (uint16_t)esp_random();
    uint16_t seq = ++s_seq;
    pkt.hdr.type = ICMP_ECHO;
    pkt.hdr.id = htons(id);
    pkt.hdr.seqno = htons(seq);
    memcpy(pkt.payload, "esp32-wol-ping-probe....", sizeof(pkt.payload));
    pkt.hdr.chksum = inet_chksum(&pkt, sizeof(pkt));

    struct sockaddr_in to = { .sin_family = AF_INET, .sin_addr.s_addr = addr };
    int64_t start = esp_timer_get_time();
    bool ok = false;
    if (sendto(s, &pkt, sizeof(pkt), 0, (struct sockaddr *)&to, sizeof(to)) > 0) {
        uint8_t buf[96];
        for (;;) {
            int64_t elapsed_ms = (esp_timer_get_time() - start) / 1000;
            if (elapsed_ms >= timeout_ms) break;
            uint32_t left = timeout_ms - (uint32_t)elapsed_ms;
            struct timeval tv = { .tv_sec = left / 1000, .tv_usec = (left % 1000) * 1000 };
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            struct sockaddr_in from;
            socklen_t fl = sizeof(from);
            int len = recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fl);
            if (len <= 0) break;
            int ihl = (buf[0] & 0x0F) * 4;
            if (len < ihl + (int)sizeof(struct icmp_echo_hdr)) continue;
            struct icmp_echo_hdr *r = (struct icmp_echo_hdr *)(buf + ihl);
            if (from.sin_addr.s_addr == addr && r->type == ICMP_ER &&
                ntohs(r->id) == id && ntohs(r->seqno) == seq) {
                ok = true;
                if (rtt_ms) *rtt_ms = (uint32_t)((esp_timer_get_time() - start) / 1000);
                break;
            }
        }
    }
    close(s);
    return ok;
}

/* ---------------------------------------------------------------- TCP probe */

static bool tcp_probe(uint32_t addr, uint32_t timeout_ms, uint32_t *rtt_ms)
{
    /* Ports that are open (or at least answer with RST) on typical PCs/servers:
     * SMB, RDP, SSH, HTTP, Apple devices */
    static const uint16_t ports[] = { 445, 3389, 22, 80, 62078 };
    const int n = sizeof(ports) / sizeof(ports[0]);
    int fds[sizeof(ports) / sizeof(ports[0])];
    int maxfd = -1;
    int64_t start = esp_timer_get_time();

    for (int i = 0; i < n; i++) {
        fds[i] = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fds[i] < 0) continue;
        fcntl(fds[i], F_SETFL, fcntl(fds[i], F_GETFL, 0) | O_NONBLOCK);
        struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(ports[i]), .sin_addr.s_addr = addr };
        int r = connect(fds[i], (struct sockaddr *)&to, sizeof(to));
        if (r == 0) {   /* connected immediately */
            for (int j = 0; j <= i; j++) if (fds[j] >= 0) close(fds[j]);
            for (int j = i + 1; j < n; j++) fds[j] = -1;
            if (rtt_ms) *rtt_ms = 1;
            return true;
        }
        if (errno != EINPROGRESS) {
            bool refused = errno == ECONNREFUSED || errno == ECONNRESET;
            close(fds[i]);
            fds[i] = -1;
            if (refused) {
                for (int j = 0; j < i; j++) if (fds[j] >= 0) close(fds[j]);
                if (rtt_ms) *rtt_ms = 1;
                return true;
            }
            continue;
        }
        if (fds[i] > maxfd) maxfd = fds[i];
    }

    bool alive = false;
    while (!alive && maxfd >= 0) {
        int64_t elapsed_ms = (esp_timer_get_time() - start) / 1000;
        if (elapsed_ms >= timeout_ms) break;
        uint32_t left = timeout_ms - (uint32_t)elapsed_ms;
        fd_set wfds;
        FD_ZERO(&wfds);
        int open_count = 0;
        for (int i = 0; i < n; i++) if (fds[i] >= 0) { FD_SET(fds[i], &wfds); open_count++; }
        if (!open_count) break;
        struct timeval tv = { .tv_sec = left / 1000, .tv_usec = (left % 1000) * 1000 };
        int r = select(maxfd + 1, NULL, &wfds, NULL, &tv);
        if (r <= 0) break;
        for (int i = 0; i < n; i++) {
            if (fds[i] < 0 || !FD_ISSET(fds[i], &wfds)) continue;
            int err = 0;
            socklen_t el = sizeof(err);
            getsockopt(fds[i], SOL_SOCKET, SO_ERROR, &err, &el);
            if (err == 0 || err == ECONNREFUSED || err == ECONNRESET) {
                alive = true;
            }
            close(fds[i]);
            fds[i] = -1;
        }
    }
    for (int i = 0; i < n; i++) if (fds[i] >= 0) close(fds[i]);
    if (alive && rtt_ms) *rtt_ms = (uint32_t)((esp_timer_get_time() - start) / 1000);
    return alive;
}

bool net_host_alive(uint32_t addr, uint32_t *rtt_ms)
{
    if (net_ping(addr, 700, rtt_ms)) return true;
    return tcp_probe(addr, 800, rtt_ms);
}

/* --------------------------------------------------------------------- ARP */

#define ARP_COPY_MAX ARP_TABLE_SIZE

struct arp_call {
    struct tcpip_api_call_data base;   /* must be first */
    const uint32_t *addrs;
    size_t n;
    size_t found;
    uint32_t ip[ARP_COPY_MAX];
    uint8_t mac[ARP_COPY_MAX][6];
};

static struct netif *sta_lwip_netif(void)
{
    esp_netif_t *nif = wifi_mgr_sta_netif();
    return nif ? (struct netif *)esp_netif_get_netif_impl(nif) : NULL;
}

static err_t arp_request_fn(struct tcpip_api_call_data *d)
{
    struct arp_call *c = (struct arp_call *)d;
    struct netif *nif = sta_lwip_netif();
    if (!nif || !netif_is_up(nif)) return ERR_IF;
    for (size_t i = 0; i < c->n; i++) {
        ip4_addr_t a = { .addr = c->addrs[i] };
        etharp_request(nif, &a);
    }
    return ERR_OK;
}

static err_t arp_dump_fn(struct tcpip_api_call_data *d)
{
    struct arp_call *c = (struct arp_call *)d;
    struct netif *want = sta_lwip_netif();
    c->found = 0;
    for (size_t i = 0; i < ARP_TABLE_SIZE && c->found < ARP_COPY_MAX; i++) {
        ip4_addr_t *ip;
        struct netif *nif;
        struct eth_addr *eth;
        if (etharp_get_entry(i, &ip, &nif, &eth) && nif == want) {
            c->ip[c->found] = ip->addr;
            memcpy(c->mac[c->found], eth->addr, 6);
            c->found++;
        }
    }
    return ERR_OK;
}

void net_arp_request(const uint32_t *addrs, size_t n)
{
    struct arp_call c = { .addrs = addrs, .n = n };
    tcpip_api_call(arp_request_fn, &c.base);
}

void net_arp_foreach(arp_entry_cb_t cb, void *ctx)
{
    struct arp_call c = { 0 };
    tcpip_api_call(arp_dump_fn, &c.base);
    for (size_t i = 0; i < c.found; i++) cb(c.ip[i], c.mac[i], ctx);
}

struct lookup_ctx {
    uint32_t addr;
    uint8_t *mac;
    bool found;
};

static void lookup_cb(uint32_t addr, const uint8_t mac[6], void *ctx)
{
    struct lookup_ctx *l = ctx;
    if (addr == l->addr) {
        memcpy(l->mac, mac, 6);
        l->found = true;
    }
}

bool net_arp_lookup(uint32_t addr, uint8_t mac[6])
{
    struct lookup_ctx l = { .addr = addr, .mac = mac };
    net_arp_foreach(lookup_cb, &l);
    return l.found;
}
