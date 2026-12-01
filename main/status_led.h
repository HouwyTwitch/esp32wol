#pragma once

#include <stdint.h>

typedef enum {
    LED_BOOT = 0,       /* dim white */
    LED_SETUP,          /* magenta blink: setup / recovery access point */
    LED_CONNECTING,     /* blue fast blink: joining WiFi */
    LED_ONLINE,         /* green: WiFi up (and Tailscale up or disabled) */
    LED_TS_PENDING,     /* yellow: WiFi up, Tailscale not connected yet */
    LED_TS_ATTENTION,   /* orange blink: Tailscale needs login / key rejected */
    LED_HOLD_AP,        /* magenta solid: button held long enough for recovery AP */
    LED_HOLD_RESET,     /* red fast blink: button held long enough for factory reset */
} led_mode_t;

void status_led_init(void);
void status_led_set_mode(led_mode_t mode);
/** Overrides the mode while the button is held (LED_BOOT = no override). */
void status_led_set_override(led_mode_t mode);
/** Short flash pattern, e.g. when a magic packet is sent. */
void status_led_flash(uint8_t r, uint8_t g, uint8_t b, int count);
void status_led_set_brightness(uint8_t brightness);
