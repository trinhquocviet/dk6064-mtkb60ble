# `firmware/common/stm32/src/keyboard/led.c` & `led.h`

## Purpose
Non-blocking `uptime_ms`-driven indicator controller for active-LOW `PIN_LED_ESC` (blink patterns) and `PIN_LED_CAPS` (Caps Lock). MTKB60BLE: `PC11` / `PB8`. DK6064: `PC3` / `PB5`; the `LCTRL` LED on `PA15` follows `WK_PIN` and is not driven here, with zero `delay_ms()` blocking loops.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `LED_FLAG_WAKE_BLINK` | `0x01U` | Enables wake confirmation blink |
| `LED_FLAG_BLE_CAPS` | `0x02U` | Enables Caps Lock LED on `PB8` in BLE mode |
| `LED_FLAG_USB_LEDS` | `0x04U` | Enables `PC11`/`PB8` status LEDs in USB mode |
| `LED_ACTIVE_INDICATION_MS` | `5000U` | Solid ESC LED (`PC11`) length (`led_blink_pattern(1, 5000, 0, now)`) after power-on/reset and Soft-Lock unlock (Space+U, USB plug, Vial) (`AUD-159`). |
| `LED_WAKE_INDICATION_MS` | `1500U` | Solid ESC LED (`PC11`) length (`led_blink_pattern(1, 1500, 0, now)`) on BLE Deep Sleep wake (`out->indicate_ms` in `power_save.c`); cuts wake LED + STM32 keep-awake energy by 70% versus 5 s; never set on Light STOP wakes or USB resume. |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `led_init` | `void -> void` | Pre-writes both LEDs HIGH (off) and configures `PC11`/`PB8` push-pull output. |
| `led_all_off` | `void -> void` | Turns off static indicators before sleep without cancelling an active `led_blink_pattern`. |
| `led_blink_pattern` | `(uint8_t count, uint16_t on_ms, uint16_t off_ms, uint32_t now_ms) -> void` | Starts a non-blocking `PC11` blink sequence. |
| `led_is_blinking` | `void -> bool` | Keep-awake predicate while blink pattern is active. |
| `led_update` | `(bool is_usb, bool sleeping, bool caps_on, uint8_t flags, uint32_t now_ms) -> void` | Advances blink phase and drives `PC11`/`PB8` respecting `sleeping` and `flags`. |
| `led_set_raw` | `(bool esc_on, bool caps_on) -> void` | Writes active-LOW pin states directly. |
| `led_test_esc_on`, `led_test_caps_on` | `HOST_TEST` helpers | Inspect logical active state of `PC11` and `PB8` in host unit tests. |

## Hardware Registers & Notes
- `PC11` and `PB8` are active-LOW sinks (`false` = LED on, `true` = LED off).
