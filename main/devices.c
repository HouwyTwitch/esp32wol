#include "devices.h"

#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "event_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

static const char *TAG = "devices";

#define NVS_NS      "woldev"
#define NVS_KEY     "list"
#define BLOB_MAGIC  0x57444556u   /* "WDEV" */
#define BLOB_VER    1

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    uint16_t next_id;
    uint16_t record_size;
} blob_hdr_t;

static device_t s_dev[CONFIG_WOL_MAX_DEVICES];
static device_status_t s_st[CONFIG_WOL_MAX_DEVICES];
static int s_count;
static uint16_t s_next_id = 1;
static SemaphoreHandle_t s_lock;

static esp_err_t save(void)
{
    size_t size = sizeof(blob_hdr_t) + s_count * sizeof(device_t);
    uint8_t *buf = malloc(size);
    if (!buf) return ESP_ERR_NO_MEM;
    blob_hdr_t hdr = { BLOB_MAGIC, BLOB_VER, (uint16_t)s_count, s_next_id, sizeof(device_t) };
    memcpy(buf, &hdr, sizeof(hdr));
    memcpy(buf + sizeof(hdr), s_dev, s_count * sizeof(device_t));

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, NVS_KEY, buf, size);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    free(buf);
    if (err != ESP_OK) ESP_LOGE(TAG, "Save failed: %s", esp_err_to_name(err));
    return err;
}

esp_err_t devices_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return ESP_OK;
    size_t size = 0;
    if (nvs_get_blob(h, NVS_KEY, NULL, &size) == ESP_OK && size >= sizeof(blob_hdr_t)) {
        uint8_t *buf = malloc(size);
        if (buf && nvs_get_blob(h, NVS_KEY, buf, &size) == ESP_OK) {
            blob_hdr_t hdr;
            memcpy(&hdr, buf, sizeof(hdr));
            if (hdr.magic == BLOB_MAGIC && hdr.record_size == sizeof(device_t) &&
                size >= sizeof(hdr) + hdr.count * sizeof(device_t)) {
                s_count = hdr.count > CONFIG_WOL_MAX_DEVICES ? CONFIG_WOL_MAX_DEVICES : hdr.count;
                memcpy(s_dev, buf + sizeof(hdr), s_count * sizeof(device_t));
                s_next_id = hdr.next_id ? hdr.next_id : 1;
                for (int i = 0; i < s_count; i++) {
                    s_dev[i].name[DEVICE_NAME_MAX] = '\0';
                    s_dev[i].ip[15] = '\0';
                    s_dev[i].target[DEVICE_TARGET_MAX] = '\0';
                    s_dev[i].icon[sizeof(s_dev[i].icon) - 1] = '\0';
                }
            } else {
                ESP_LOGW(TAG, "Unknown device list format, ignored");
            }
        }
        free(buf);
    }
    nvs_close(h);
    ESP_LOGI(TAG, "%d devices", s_count);
    return ESP_OK;
}

static int index_of(uint16_t id)
{
    for (int i = 0; i < s_count; i++) if (s_dev[i].id == id) return i;
    return -1;
}

int devices_snapshot(device_t *out, device_status_t *status, int max)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = s_count < max ? s_count : max;
    if (out) memcpy(out, s_dev, n * sizeof(device_t));
    if (status) memcpy(status, s_st, n * sizeof(device_status_t));
    xSemaphoreGive(s_lock);
    return n;
}

bool devices_get(uint16_t id, device_t *out, device_status_t *status)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int i = index_of(id);
    if (i >= 0) {
        if (out) *out = s_dev[i];
        if (status) *status = s_st[i];
    }
    xSemaphoreGive(s_lock);
    return i >= 0;
}

esp_err_t devices_add(device_t *dev)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = ESP_ERR_NO_MEM;
    if (s_count < CONFIG_WOL_MAX_DEVICES) {
        dev->id = s_next_id++;
        if (s_next_id == 0) s_next_id = 1;
        s_dev[s_count] = *dev;
        memset(&s_st[s_count], 0, sizeof(device_status_t));
        s_count++;
        err = save();
    }
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t devices_update(const device_t *dev)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int i = index_of(dev->id);
    esp_err_t err = ESP_ERR_NOT_FOUND;
    if (i >= 0) {
        bool addr_changed = strcmp(s_dev[i].ip, dev->ip) != 0 || memcmp(s_dev[i].mac, dev->mac, 6) != 0;
        s_dev[i] = *dev;
        if (addr_changed) {
            uint32_t wake = s_st[i].last_wake;
            int64_t wake_wall = s_st[i].last_wake_wall;
            memset(&s_st[i], 0, sizeof(device_status_t));
            s_st[i].last_wake = wake;
            s_st[i].last_wake_wall = wake_wall;
        }
        err = save();
    }
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t devices_delete(uint16_t id)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int i = index_of(id);
    esp_err_t err = ESP_ERR_NOT_FOUND;
    if (i >= 0) {
        memmove(&s_dev[i], &s_dev[i + 1], (s_count - i - 1) * sizeof(device_t));
        memmove(&s_st[i], &s_st[i + 1], (s_count - i - 1) * sizeof(device_status_t));
        s_count--;
        err = save();
    }
    xSemaphoreGive(s_lock);
    return err;
}

int devices_find_by_mac(const uint8_t mac[6])
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int id = -1;
    for (int i = 0; i < s_count; i++) {
        if (memcmp(s_dev[i].mac, mac, 6) == 0) {
            id = s_dev[i].id;
            break;
        }
    }
    xSemaphoreGive(s_lock);
    return id;
}

void devices_set_status(uint16_t id, bool alive, uint32_t rtt_ms, const char *ip)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int i = index_of(id);
    if (i >= 0) {
        device_status_t *st = &s_st[i];
        dev_state_t prev = st->state;
        uint32_t now = uptime_s();
        st->last_check = now;
        if (ip) strlcpy(st->seen_ip, ip, sizeof(st->seen_ip));
        if (alive) {
            st->state = DEV_ONLINE;
            st->rtt_ms = rtt_ms;
            st->last_seen = now;
        } else {
            st->state = DEV_OFFLINE;
        }
        if (prev != DEV_UNKNOWN && prev != st->state) {
            event_log(alive ? EVT_OK : EVT_INFO, "«%s» %s", s_dev[i].name, alive ? "в сети" : "не в сети");
        }
    }
    xSemaphoreGive(s_lock);
}

void devices_mark_woken(uint16_t id)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int i = index_of(id);
    if (i >= 0) {
        s_st[i].last_wake = uptime_s();
        s_st[i].last_wake_wall = wall_time();
        s_st[i].fast_until = uptime_s() + 300;   /* watch it closely for 5 minutes */
        s_st[i].last_check = 0;
    }
    xSemaphoreGive(s_lock);
}
