#ifndef KEYBOARD_LED_H
#define KEYBOARD_LED_H

#include <stdbool.h>
#include <stdint.h>

void led_init(void);
void led_all_off(void);
/* Diagnostic: bit0 = PIN_LED_POWER (PC11), bit1 = PIN_LED_MODE (PA8), bit2 = PIN_LED_CAPS (PB8) */
void led_set_raw(uint8_t mask);
void led_pulse_ble_wake(uint32_t now_ms);
void led_blink_pattern(uint8_t count, uint16_t on_ms, uint16_t off_ms, uint32_t now_ms);
bool led_is_blinking(void);
void led_update(bool is_usb_mode, bool is_sleeping, bool caps_on, uint8_t led_flags, uint32_t now_ms);

#ifdef HOST_TEST
bool led_test_get_state(uint8_t pin_def);
#endif

#endif /* KEYBOARD_LED_H */
