/*
 * LAN scanner: ARP sweep of the station subnet, then host names from
 * mDNS (reverse lookup sent to each host), NetBIOS node status and a
 * DNS PTR query to the local resolver (usually the router).
 */
#include "scanner.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "devices.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "event_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "netutil.h"
#include "oui_table.h"
#include "settings.h"
#include "wifi_mgr.h"

static const char *TAG = "scanner";

#define MAX_HOSTS     512
#define MAX_SWEEP     1024      /* never sweep more than a /22 */
#define ARP_BATCH     7         /* lwIP's ARP cache has only 10 entries */
#define NAME_LEN      48

enum { F_SELF = 1, F_GATEWAY = 2 };
enum { SRC_NONE = 0, SRC_DNS = 1, SRC_NETBIOS = 2, SRC_MDNS = 3 };

typedef struct {
    uint32_t ip;                 /* network order */
    uint8_t mac[6];
    uint8_t flags;
    uint8_t name_src;
    char name[NAME_LEN];
} host_t;

typedef enum { ST_IDLE, ST_SWEEP, ST_NAMES, ST_DONE, ST_ERROR } scan_state_t;

static SemaphoreHandle_t s_lock;
static host_t *s_hosts;
static int s_capacity;
static int s_count;
static volatile scan_state_t s_state = ST_IDLE;
static volatile int s_done, s_total;
static uint32_t s_started, s_finished;
static char s_subnet[24];
static uint32_t s_net, s_mask;   /* network order */

/* ------------------------------------------------------------------ hosts */

static int find_host(uint32_t ip)
{
    for (int i = 0; i < s_count; i++) if (s_hosts[i].ip == ip) return i;
    return -1;
}

static void add_host(uint32_t ip, const uint8_t mac[6], uint8_t flags)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int i = find_host(ip);
    if (i < 0 && s_count < s_capacity) {
        i = s_count++;
        memset(&s_hosts[i], 0, sizeof(host_t));
        s_hosts[i].ip = ip;
    }
    if (i >= 0) {
        memcpy(s_hosts[i].mac, mac, 6);
        s_hosts[i].flags |= flags;
    }
    xSemaphoreGive(s_lock);
}

static void arp_cb(uint32_t ip, const uint8_t mac[6], void *ctx)
{
    (void)ctx;
    if ((ip & s_mask) == s_net) add_host(ip, mac, 0);
}

static void set_name(uint32_t ip, const char *name, uint8_t src)
{
    char clean[NAME_LEN];
    int n = 0;
    for (const char *p = name; *p && *p != '.' && n < NAME_LEN - 1; p++) {
        unsigned char c = (unsigned char)*p;
        clean[n++] = (c >= 0x20 && c != '"' && c != '\\') ? (char)c : '_';
    }
    while (n > 0 && clean[n - 1] == ' ') n--;
    clean[n] = '\0';
    if (!n) return;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    int i = find_host(ip);
    if (i >= 0 && src > s_hosts[i].name_src) {
        strlcpy(s_hosts[i].name, clean, NAME_LEN);
        s_hosts[i].name_src = src;
    }
    xSemaphoreGive(s_lock);
}

/* --------------------------------------------------------------- DNS bits */

/* Build a PTR query for d.c.b.a.in-addr.arpa. Returns its length. */
static int build_ptr_query(uint8_t *buf, uint16_t id, uint32_t ip)
{
    const uint8_t *b = (const uint8_t *)&ip;
    memset(buf, 0, 12);
    buf[0] = id >> 8;
    buf[1] = id & 0xFF;
    buf[5] = 1;   /* QDCOUNT */
    int p = 12;
    for (int k = 3; k >= 0; k--) {
        char lbl[4];
        int l = snprintf(lbl, sizeof(lbl), "%u", b[k]);
        buf[p++] = (uint8_t)l;
        memcpy(buf + p, lbl, l);
        p += l;
    }
    buf[p++] = 7; memcpy(buf + p, "in-addr", 7); p += 7;
    buf[p++] = 4; memcpy(buf + p, "arpa", 4); p += 4;
    buf[p++] = 0;
    buf[p++] = 0; buf[p++] = 12;   /* PTR */
    buf[p++] = 0; buf[p++] = 1;    /* IN */
    return p;
}

/* Decode a (possibly compressed) name at *pos into out ("a.b.c").
 * *pos is moved past the name. Returns false on malformed input. */
static bool dns_name(const uint8_t *buf, int len, int *pos, char *out, int out_len)
{
    int p = *pos, o = 0, jumps = 0;
    bool jumped = false;
    while (p < len) {
        uint8_t l = buf[p];
        if (l == 0) {
            if (!jumped) *pos = p + 1;
            if (o == 0 && out_len) out[0] = '\0';
            else if (o > 0) out[o - 1] = '\0';
            return true;
        }
        if ((l & 0xC0) == 0xC0) {
            if (p + 1 >= len || ++jumps > 8) return false;
            if (!jumped) *pos = p + 2;
            jumped = true;
            p = ((l & 0x3F) << 8) | buf[p + 1];
            continue;
        }
        if (l > 63 || p + 1 + l > len) return false;
        for (int k = 0; k < l && o < out_len - 2; k++) out[o++] = (char)buf[p + 1 + k];
        if (o < out_len - 1) out[o++] = '.';
        p += l + 1;
    }
    return false;
}

static bool parse_reverse(const char *name, uint32_t *ip)
{
    unsigned a, b, c, d;
    char tail[16];
    if (sscanf(name, "%u.%u.%u.%u.%15s", &d, &c, &b, &a, tail) != 5) return false;
    if (strcasecmp(tail, "in-addr.arpa") != 0 || a > 255 || b > 255 || c > 255 || d > 255) return false;
    uint8_t bytes[4] = { (uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d };
    memcpy(ip, bytes, 4);
    return true;
}

static void handle_dns_reply(const uint8_t *buf, int len, uint8_t src)
{
    if (len < 12 || !(buf[2] & 0x80)) return;
    int qd = (buf[4] << 8) | buf[5];
    int an = (buf[6] << 8) | buf[7];
    int p = 12;
    char name[128];
    for (int i = 0; i < qd; i++) {
        if (!dns_name(buf, len, &p, name, sizeof(name))) return;
        p += 4;
    }
    for (int i = 0; i < an && p < len; i++) {
        char owner[128];
        if (!dns_name(buf, len, &p, owner, sizeof(owner)) || p + 10 > len) return;
        uint16_t type = (buf[p] << 8) | buf[p + 1];
        uint16_t rdlen = (buf[p + 8] << 8) | buf[p + 9];
        p += 10;
        if (p + rdlen > len) return;
        if (type == 12) {
            int rp = p;
            uint32_t ip;
            if (dns_name(buf, len, &rp, name, sizeof(name)) && parse_reverse(owner, &ip)) {
                set_name(ip, name, src);
            }
        }
        p += rdlen;
    }
}

/* NetBIOS node status request for "*" */
static int build_nbstat(uint8_t *buf, uint16_t id)
{
    memset(buf, 0, 50);
    buf[0] = id >> 8;
    buf[1] = id & 0xFF;
    buf[5] = 1;
    buf[12] = 0x20;
    buf[13] = 'C';
    buf[14] = 'K';
    for (int i = 15; i < 45; i++) buf[i] = 'A';
    buf[45] = 0;
    buf[47] = 0x21;   /* NBSTAT */
    buf[49] = 0x01;   /* IN */
    return 50;
}

static void handle_nbstat_reply(uint32_t ip, const uint8_t *buf, int len)
{
    if (len < 57 || !(buf[2] & 0x80)) return;
    int p = 12;
    if ((buf[p] & 0xC0) == 0xC0) p += 2;
    else { while (p < len && buf[p]) p += buf[p] + 1; p++; }
    p += 10;   /* type, class, ttl, rdlength */
    if (p >= len) return;
    int num = buf[p++];
    for (int i = 0; i < num && p + 18 <= len; i++, p += 18) {
        uint8_t suffix = buf[p + 15];
        uint16_t flags = (buf[p + 16] << 8) | buf[p + 17];
        if (suffix == 0x00 && !(flags & 0x8000)) {   /* workstation, unique */
            char name[16];
            memcpy(name, buf + p, 15);
            name[15] = '\0';
            set_name(ip, name, SRC_NETBIOS);
            return;
        }
    }
}

static int udp_socket(void)
{
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s >= 0) fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    return s;
}

static void send_retry(int s, const uint8_t *buf, int len, uint32_t ip, uint16_t port)
{
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = ip };
    for (int attempt = 0; attempt < 3; attempt++) {
        if (sendto(s, buf, len, 0, (struct sockaddr *)&to, sizeof(to)) >= 0) return;
        vTaskDelay(pdMS_TO_TICKS(20));   /* ENOMEM: lwIP queue full */
    }
}

static void resolve_names(uint32_t dns_server)
{
    int nb = udp_socket(), md = udp_socket(), dn = dns_server ? udp_socket() : -1;
    if (nb < 0 || md < 0) goto out;

    /* Snapshot the addresses: the list does not change any more */
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_count;
    uint32_t *ips = malloc(n * sizeof(uint32_t));
    if (ips) for (int i = 0; i < n; i++) ips[i] = s_hosts[i].ip;
    xSemaphoreGive(s_lock);
    if (!ips) goto out;

    uint8_t q[64];
    for (int i = 0; i < n; i++) {
        if (s_hosts[i].flags & F_SELF) continue;
        int l = build_nbstat(q, (uint16_t)(0x4E00 + i));
        send_retry(nb, q, l, ips[i], 137);
        l = build_ptr_query(q, (uint16_t)(0x6D00 + i), ips[i]);
        send_retry(md, q, l, ips[i], 5353);      /* legacy unicast mDNS */
        if (dn >= 0) send_retry(dn, q, l, dns_server, 53);
        if (i % 8 == 7) vTaskDelay(pdMS_TO_TICKS(10));
    }

    uint8_t buf[600];
    int64_t until = (int64_t)xTaskGetTickCount() + pdMS_TO_TICKS(2500);
    while ((int64_t)xTaskGetTickCount() < until) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(nb, &rfds);
        FD_SET(md, &rfds);
        int maxfd = nb > md ? nb : md;
        if (dn >= 0) { FD_SET(dn, &rfds); if (dn > maxfd) maxfd = dn; }
        struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
        if (select(maxfd + 1, &rfds, NULL, NULL, &tv) <= 0) continue;
        struct sockaddr_in from;
        socklen_t fl;
        int len;
        if (FD_ISSET(nb, &rfds)) {
            fl = sizeof(from);
            while ((len = recvfrom(nb, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fl)) > 0) {
                handle_nbstat_reply(from.sin_addr.s_addr, buf, len);
                fl = sizeof(from);
            }
        }
        if (FD_ISSET(md, &rfds)) {
            fl = sizeof(from);
            while ((len = recvfrom(md, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fl)) > 0) {
                handle_dns_reply(buf, len, SRC_MDNS);
                fl = sizeof(from);
            }
        }
        if (dn >= 0 && FD_ISSET(dn, &rfds)) {
            fl = sizeof(from);
            while ((len = recvfrom(dn, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fl)) > 0) {
                handle_dns_reply(buf, len, SRC_DNS);
                fl = sizeof(from);
            }
        }
    }
    free(ips);
out:
    if (nb >= 0) close(nb);
    if (md >= 0) close(md);
    if (dn >= 0) close(dn);
}

/* ------------------------------------------------------------------- task */

static void scan_task(void *arg)
{
    (void)arg;
    esp_netif_ip_info_t info;
    if (!wifi_mgr_get_sta_ip(&info)) {
        s_state = ST_ERROR;
        vTaskDelete(NULL);
        return;
    }

    uint32_t ip_h = ntohl(info.ip.addr);
    uint32_t mask_h = ntohl(info.netmask.addr);
    if (mask_h < 0xFFFFFC00u) mask_h = 0xFFFFFF00u;   /* larger than /22: scan our /24 */
    uint32_t net_h = ip_h & mask_h;
    uint32_t hosts = (~mask_h) - 1;
    if (hosts > MAX_SWEEP) hosts = MAX_SWEEP;
    s_net = htonl(net_h);
    s_mask = htonl(mask_h);
    int prefix = __builtin_popcount(mask_h);
    char net_s[16];
    ip_format(s_net, net_s);
    snprintf(s_subnet, sizeof(s_subnet), "%s/%d", net_s, prefix);

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_count = 0;
    s_total = (int)hosts;
    s_done = 0;
    xSemaphoreGive(s_lock);

    /* This device */
    uint8_t mymac[6];
    esp_read_mac(mymac, ESP_MAC_WIFI_STA);
    add_host(info.ip.addr, mymac, F_SELF);
    set_name(info.ip.addr, g_settings.hostname, SRC_MDNS);

    uint32_t batch[ARP_BATCH];
    uint32_t h = 1;
    while (h <= hosts) {
        int n = 0;
        while (n < ARP_BATCH && h <= hosts) {
            uint32_t a = net_h + h++;
            if (a != ip_h) batch[n++] = htonl(a);
        }
        if (n) {
            net_arp_request(batch, n);
            vTaskDelay(pdMS_TO_TICKS(40));
            net_arp_request(batch, n);    /* WiFi drops frames: ask twice */
            vTaskDelay(pdMS_TO_TICKS(260));
            net_arp_foreach(arp_cb, NULL);
        }
        s_done = (int)(h - 1);
    }
    vTaskDelay(pdMS_TO_TICKS(300));
    net_arp_foreach(arp_cb, NULL);
    s_done = s_total;

    /* Gateway flag */
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int gi = find_host(info.gw.addr);
    if (gi >= 0) s_hosts[gi].flags |= F_GATEWAY;
    xSemaphoreGive(s_lock);

    s_state = ST_NAMES;
    uint32_t dns = 0;
    esp_netif_dns_info_t d;
    if (esp_netif_get_dns_info(wifi_mgr_sta_netif(), ESP_NETIF_DNS_MAIN, &d) == ESP_OK &&
        d.ip.type == ESP_IPADDR_TYPE_V4 && (d.ip.u_addr.ip4.addr & s_mask) == s_net) {
        dns = d.ip.u_addr.ip4.addr;   /* only ask a resolver inside the LAN */
    }
    resolve_names(dns);

    s_finished = uptime_s();
    s_state = ST_DONE;
    ESP_LOGI(TAG, "Scan of %s done: %d hosts in %lu s", s_subnet, s_count, (unsigned long)(s_finished - s_started));
    event_log(EVT_INFO, "Сканирование %s: найдено устройств — %d", s_subnet, s_count);
    vTaskDelete(NULL);
}

void scanner_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_capacity = MAX_HOSTS;
    s_hosts = heap_caps_calloc(s_capacity, sizeof(host_t), MALLOC_CAP_SPIRAM);
    if (!s_hosts) {
        s_capacity = MAX_HOSTS / 4;   /* no PSRAM */
        s_hosts = calloc(s_capacity, sizeof(host_t));
    }
}

bool scanner_running(void)
{
    return s_state == ST_SWEEP || s_state == ST_NAMES;
}

esp_err_t scanner_start(void)
{
    if (!s_hosts) return ESP_ERR_NO_MEM;
    if (scanner_running()) return ESP_ERR_INVALID_STATE;
    if (!wifi_mgr_sta_connected()) return ESP_ERR_INVALID_STATE;
    s_state = ST_SWEEP;
    s_started = uptime_s();
    s_finished = 0;
    if (xTaskCreate(scan_task, "scan", 6144, NULL, 3, NULL) != pdPASS) {
        s_state = ST_ERROR;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

static int cmp_ip(const void *a, const void *b)
{
    uint32_t x = ntohl(((const host_t *)a)->ip), y = ntohl(((const host_t *)b)->ip);
    return x < y ? -1 : x > y;
}

void scanner_to_json(cJSON *obj)
{
    static const char *const states[] = { "idle", "sweep", "names", "done", "error" };
    cJSON_AddStringToObject(obj, "state", states[s_state]);
    cJSON_AddBoolToObject(obj, "running", scanner_running());
    cJSON_AddNumberToObject(obj, "done", s_done);
    cJSON_AddNumberToObject(obj, "total", s_total);
    cJSON_AddStringToObject(obj, "subnet", s_subnet);
    cJSON_AddNumberToObject(obj, "started", s_started);
    cJSON_AddNumberToObject(obj, "finished", s_finished);
    cJSON_AddNumberToObject(obj, "now", uptime_s());

    cJSON *arr = cJSON_AddArrayToObject(obj, "hosts");
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!scanner_running() && s_count > 1) qsort(s_hosts, s_count, sizeof(host_t), cmp_ip);
    for (int i = 0; i < s_count; i++) {
        const host_t *h = &s_hosts[i];
        char ip[16], mac[18];
        ip_format(h->ip, ip);
        mac_format(h->mac, mac);
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "ip", ip);
        cJSON_AddStringToObject(o, "mac", mac);
        cJSON_AddStringToObject(o, "name", h->name);
        const char *vendor = oui_lookup(h->mac);
        if (!vendor && (h->mac[0] & 0x02)) vendor = "Случайный MAC";
        cJSON_AddStringToObject(o, "vendor", vendor ? vendor : "");
        if (h->flags & F_SELF) cJSON_AddBoolToObject(o, "self", true);
        if (h->flags & F_GATEWAY) cJSON_AddBoolToObject(o, "gateway", true);
        int dev = devices_find_by_mac(h->mac);
        if (dev >= 0) cJSON_AddNumberToObject(o, "device_id", dev);
        cJSON_AddItemToArray(arr, o);
    }
    xSemaphoreGive(s_lock);
}

bool scanner_lookup_mac(const uint8_t mac[6], uint32_t *addr)
{
    bool found = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (int i = 0; i < s_count; i++) {
        if (memcmp(s_hosts[i].mac, mac, 6) == 0 && !(s_hosts[i].flags & F_SELF)) {
            *addr = s_hosts[i].ip;
            found = true;
            break;
        }
    }
    xSemaphoreGive(s_lock);
    return found;
}
