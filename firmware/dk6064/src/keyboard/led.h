#ifndef KEYBOARD_LED_H
#define KEYBOARD_LED_H

#include <stdbool.h>
#include <stdint.h>

void led_init(void);
void led_all_off(void);
void led_pulse_ble_wake(uint32_t now_ms);
void led_blink_soft_lock(void);
void led_blink_pattern(uint8_t count, uint16_t on_ms, uint16_t off_ms, uint32_t now_ms);
void led_blink_esc(uint8_t count, uint32_t now_ms);
bool led_is_blinking(void);
void led_update(bool is_usb_mode, bool is_sleeping, bool caps_on, uint8_t led_flags, uint32_t now_ms);

#ifdef HOST_TEST
bool led_test_get_state(uint8_t pin_def);
#endif

#endif /* KEYBOARD_LED_H */
