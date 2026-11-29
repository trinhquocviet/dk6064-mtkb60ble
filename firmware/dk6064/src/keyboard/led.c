#include "keyboard/led.h"
#include "board_dk6064.h"
#ifndef HOST_TEST
#include "hal/clock.h"
#include "hal/gpio.h"
#endif

#define BLE_WAKE_BLINK_MS 120U

static uint32_t s_blink_until_ms = 0U;
static bool     s_blink_active = false;

static bool     s_pat_active = false;
static uint8_t  s_pat_count = 0U;
static uint16_t s_pat_on_ms = 0U;
static uint16_t s_pat_off_ms = 0U;
static uint32_t s_pat_start_ms = 0U;

#ifdef HOST_TEST
static bool s_test_power = false;
static bool s_test_mode = false;
static bool s_test_caps = false;

bool led_test_get_state(uint8_t pin_def) {
    if (pin_def == PIN_LED_POWER) return s_test_power;
    if (pin_def == PIN_LED_MODE)  return s_test_mode;
    if (pin_def == PIN_LED_CAPS)  return s_test_caps;
    return false;
}
#endif

static void set_led(uint8_t pin, bool on) {
#ifdef HOST_TEST
    if (pin == PIN_LED_POWER) s_test_power = on;
    if (pin == PIN_LED_MODE)  s_test_mode = on;
    if (pin == PIN_LED_CAPS)  s_test_caps = on;
#else
    /* Active LOW: false = ON, true = OFF */
    gpio_write(pin, !on);
#endif
}

void led_init(void) {
#ifndef HOST_TEST
    gpio_cfg(PIN_LED_POWER, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_cfg(PIN_LED_MODE, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_cfg(PIN_LED_CAPS, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
#endif
    s_pat_active = false;
    led_all_off();
}

void led_all_off(void) {
    /* Turn off hardware outputs; keep active non-blocking blink patterns alive */
    s_blink_active = false;
    set_led(PIN_LED_POWER, false);
    set_led(PIN_LED_MODE, false);
    set_led(PIN_LED_CAPS, false);
}

void led_pulse_ble_wake(uint32_t now_ms) {
    s_blink_until_ms = now_ms + BLE_WAKE_BLINK_MS;
    s_blink_active = true;
}

void led_blink_soft_lock(void) {
#ifndef HOST_TEST
    for (uint8_t i = 0; i < 2U; i++) {
        set_led(PIN_LED_POWER, true);
        delay_ms(60U);
        set_led(PIN_LED_POWER, false);
        delay_ms(60U);
    }
#endif
    s_pat_active = false;
    led_all_off();
}

void led_blink_pattern(uint8_t count, uint16_t on_ms, uint16_t off_ms, uint32_t now_ms) {
    if (count == 0U || on_ms == 0U) {
        s_pat_active = false;
        return;
    }
    s_pat_count = count;
    s_pat_on_ms = on_ms;
    s_pat_off_ms = off_ms;
    s_pat_start_ms = now_ms;
    s_pat_active = true;
}

void led_blink_esc(uint8_t count, uint32_t now_ms) {
    led_blink_pattern(count, 80U, 80U, now_ms);
}

bool led_is_blinking(void) {
    return s_pat_active;
}

void led_update(bool is_usb_mode, bool is_sleeping, bool caps_on, uint8_t led_flags, uint32_t now_ms) {
    if (s_pat_active) {
        uint32_t period = (uint32_t)s_pat_on_ms + (uint32_t)s_pat_off_ms;
        uint32_t total = (uint32_t)s_pat_count * period;
        uint32_t elapsed = (uint32_t)(now_ms - s_pat_start_ms);
        if (elapsed < total) {
            uint32_t phase = elapsed % period;
            bool esc_on = (phase < s_pat_on_ms);
            set_led(PIN_LED_POWER, esc_on);
            set_led(PIN_LED_MODE, false);
            set_led(PIN_LED_CAPS, false);
            return;
        }
        s_pat_active = false;
    }

    if (is_sleeping) {
        led_all_off();
        return;
    }

    if (is_usb_mode) {
        bool usb_leds = (led_flags & LED_FLAG_USB_LEDS) != 0U;
        set_led(PIN_LED_POWER, usb_leds);
        set_led(PIN_LED_MODE, usb_leds);
        set_led(PIN_LED_CAPS, caps_on);
        return;
    }

    /* BLE mode: keep Power & Mode LEDs OFF except brief wake pulse when enabled */
    bool pulse = false;
    if (s_blink_active) {
        if ((int32_t)(s_blink_until_ms - now_ms) > 0) {
            pulse = (led_flags & LED_FLAG_BLE_WAKE_BLINK) != 0U;
        } else {
            s_blink_active = false;
        }
    }

    set_led(PIN_LED_POWER, pulse);
    set_led(PIN_LED_MODE, false);
    set_led(PIN_LED_CAPS, caps_on && ((led_flags & LED_FLAG_BLE_CAPS_ALLOWED) != 0U));
}
