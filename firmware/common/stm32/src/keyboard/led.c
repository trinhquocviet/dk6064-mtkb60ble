#include "keyboard/led.h"
#include "board.h"
#include "hal/gpio.h"

typedef struct {
    uint32_t phase_ms;
    uint16_t on_ms;
    uint16_t off_ms;
    uint8_t remaining;
    bool blink_on;
    bool esc_raw;
    bool caps_raw;
} led_state_t;

static led_state_t s_led;

void led_set_raw(bool esc_on, bool caps_on) {
    s_led.esc_raw = esc_on;
    s_led.caps_raw = caps_on;
    gpio_write(PIN_LED_ESC, !esc_on);
    gpio_write(PIN_LED_CAPS, !caps_on);
}

void led_init(void) {
    gpio_write(PIN_LED_ESC, true);
    gpio_write(PIN_LED_CAPS, true);
    gpio_cfg(PIN_LED_ESC, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_cfg(PIN_LED_CAPS, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    s_led.remaining = 0U;
    s_led.blink_on = false;
    s_led.esc_raw = false;
    s_led.caps_raw = false;
}

void led_all_off(void) {
    bool esc_active = (s_led.remaining > 0U) && s_led.blink_on;

    led_set_raw(esc_active, false);
}

void led_blink_pattern(uint8_t count, uint16_t on_ms, uint16_t off_ms, uint32_t now_ms) {
    if (count == 0U || on_ms == 0U) {
        s_led.remaining = 0U;
        s_led.blink_on = false;
        return;
    }
    s_led.remaining = count;
    s_led.on_ms = on_ms;
    s_led.off_ms = off_ms;
    s_led.phase_ms = now_ms;
    s_led.blink_on = true;
    led_set_raw(true, s_led.caps_raw);
}

bool led_is_blinking(void) {
    return s_led.remaining > 0U;
}

void led_update(bool is_usb, bool sleeping, bool caps_on, uint8_t flags, uint32_t now_ms) {
    bool esc_on = false;
    bool caps_drive = false;

    if (s_led.remaining > 0U) {
        uint32_t elapsed = now_ms - s_led.phase_ms;
        if (s_led.blink_on) {
            if (elapsed >= (uint32_t)s_led.on_ms) {
                s_led.blink_on = false;
                s_led.phase_ms = now_ms;
                s_led.remaining--;
                if (s_led.remaining > 0U && s_led.off_ms == 0U) {
                    s_led.blink_on = true;
                }
            }
        } else if (elapsed >= (uint32_t)s_led.off_ms) {
            s_led.blink_on = true;
            s_led.phase_ms = now_ms;
        }
    }
    if (s_led.remaining > 0U) {
        esc_on = s_led.blink_on;
    } else if (!sleeping && is_usb && ((flags & LED_FLAG_USB_LEDS) != 0U)) {
        esc_on = true;
    }

    if (!sleeping) {
        if (is_usb) {
            caps_drive = caps_on && ((flags & LED_FLAG_USB_LEDS) != 0U);
        } else {
            caps_drive = caps_on && ((flags & LED_FLAG_BLE_CAPS) != 0U);
        }
    }
    led_set_raw(esc_on, caps_drive);
}

#ifdef HOST_TEST
bool led_test_esc_on(void) {
    return s_led.esc_raw;
}

bool led_test_caps_on(void) {
    return s_led.caps_raw;
}
#endif
