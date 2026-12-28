#ifndef KEYBOARD_LED_H
#define KEYBOARD_LED_H

#include <stdbool.h>
#include <stdint.h>

#define LED_FLAG_WAKE_BLINK 0x01U
#define LED_FLAG_BLE_CAPS   0x02U
#define LED_FLAG_USB_LEDS   0x04U
#define LED_ACTIVE_INDICATION_MS 5000U
#define LED_WAKE_INDICATION_MS   1500U

void led_init(void);
void led_all_off(void);
void led_blink_pattern(uint8_t count, uint16_t on_ms, uint16_t off_ms, uint32_t now_ms);
bool led_is_blinking(void);
void led_update(bool is_usb, bool sleeping, bool caps_on, uint8_t flags, uint32_t now_ms);
void led_set_raw(bool esc_on, bool caps_on);

#ifdef HOST_TEST
bool led_test_esc_on(void);
bool led_test_caps_on(void);
#endif

#endif
