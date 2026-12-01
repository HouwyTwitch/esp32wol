#include "status_led.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "sdkconfig.h"
#include "settings.h"

static const char *TAG = "led";

static led_strip_handle_t s_strip;
static volatile led_mode_t s_mode = LED_BOOT;
static volatile led_mode_t s_override = LED_BOOT;
static volatile uint8_t s_brightness = 24;
static volatile int s_flash_count;
static volatile uint8_t s_flash_rgb[3];

static void put(uint8_t r, uint8_t g, uint8_t b)
{
    uint32_t k = s_brightness;
    r = (uint8_t)(r * k / 255);
    g = (uint8_t)(g * k / 255);
    b = (uint8_t)(b * k / 255);
#if CONFIG_WOL_LED_RGB_ORDER
    /* The driver sends GRB; swap so that an RGB-wired LED shows the right colour */
    led_strip_set_pixel(s_strip, 0, g, r, b);
#else
    led_strip_set_pixel(s_strip, 0, r, g, b);
#endif
    led_strip_refresh(s_strip);
}

static void led_task(void *arg)
{
    (void)arg;
    uint32_t tick = 0;   /* 50 ms steps */
    for (;;) {
        if (s_flash_count > 0) {
            for (int i = 0; i < s_flash_count; i++) {
                put(s_flash_rgb[0], s_flash_rgb[1], s_flash_rgb[2]);
                vTaskDelay(pdMS_TO_TICKS(90));
                put(0, 0, 0);
                vTaskDelay(pdMS_TO_TICKS(90));
            }
            s_flash_count = 0;
        }

        led_mode_t mode = s_override != LED_BOOT ? s_override : s_mode;
        bool slow_on = (tick % 20) < 10;   /* 1 Hz */
        bool fast_on = (tick % 6) < 3;     /* ~3 Hz */
        switch (mode) {
        case LED_BOOT:         put(80, 80, 80); break;
        case LED_SETUP:        slow_on ? put(255, 0, 255) : put(0, 0, 0); break;
        case LED_CONNECTING:   fast_on ? put(0, 60, 255) : put(0, 0, 0); break;
        case LED_ONLINE:       put(0, 255, 40); break;
        case LED_TS_PENDING:   put(255, 180, 0); break;
        case LED_TS_ATTENTION: slow_on ? put(255, 80, 0) : put(0, 0, 0); break;
        case LED_HOLD_AP:      put(255, 0, 255); break;
        case LED_HOLD_RESET:   fast_on ? put(255, 0, 0) : put(0, 0, 0); break;
        }
        tick++;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void status_led_init(void)
{
    s_brightness = g_settings.led_brightness;
#if CONFIG_WOL_LED_GPIO >= 0
    led_strip_config_t strip_config = {
        .strip_gpio_num = CONFIG_WOL_LED_GPIO,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
    };
    led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10 * 1000 * 1000,
    };
    if (led_strip_new_rmt_device(&strip_config, &rmt_config, &s_strip) != ESP_OK) {
        ESP_LOGW(TAG, "No LED on GPIO%d", CONFIG_WOL_LED_GPIO);
        return;
    }
    led_strip_clear(s_strip);
    xTaskCreate(led_task, "led", 2560, NULL, 2, NULL);
#endif
}

void status_led_set_mode(led_mode_t mode)
{
    s_mode = mode;
}

void status_led_set_override(led_mode_t mode)
{
    s_override = mode;
}

void status_led_flash(uint8_t r, uint8_t g, uint8_t b, int count)
{
    s_flash_rgb[0] = r;
    s_flash_rgb[1] = g;
    s_flash_rgb[2] = b;
    s_flash_count = count;
}

void status_led_set_brightness(uint8_t brightness)
{
    s_brightness = brightness;
}
