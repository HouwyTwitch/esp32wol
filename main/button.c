#include "button.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "event_log.h"
#include "sdkconfig.h"
#include "settings.h"
#include "status_led.h"
#include "wifi_mgr.h"

static const char *TAG = "button";

#define POLL_MS     50
#define HOLD_AP_MS  3000
#define HOLD_RST_MS 10000

static void button_task(void *arg)
{
    (void)arg;
    uint32_t held_ms = 0;
    for (;;) {
        bool pressed = gpio_get_level(CONFIG_WOL_BUTTON_GPIO) == 0;
        if (pressed) {
            held_ms += POLL_MS;
            if (held_ms >= HOLD_RST_MS) status_led_set_override(LED_HOLD_RESET);
            else if (held_ms >= HOLD_AP_MS) status_led_set_override(LED_HOLD_AP);
        } else if (held_ms > 0) {
            status_led_set_override(LED_BOOT);
            if (held_ms >= HOLD_RST_MS) {
                ESP_LOGW(TAG, "Factory reset requested by button");
                settings_factory_reset();
                vTaskDelay(pdMS_TO_TICKS(300));
                esp_restart();
            } else if (held_ms >= HOLD_AP_MS) {
                event_log(EVT_WARN, "Кнопка: точка доступа восстановления включена на 10 минут");
                wifi_mgr_start_recovery_ap(10 * 60);
            }
            held_ms = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void button_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_WOL_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);
    xTaskCreate(button_task, "button", 3072, NULL, 3, NULL);
}
