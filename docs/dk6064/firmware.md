# DK6064 Custom Firmware Design

Source: [`firmware/dk6064/`](../../firmware/dk6064/). Bare-metal C + TinyUSB on the `STM32F401RBT6`, replacing the stock QMK/ChibiOS image. The stock `nRF51822` Bluetooth firmware is kept and driven over UART. Architecture ideas (power state machine, wear-levelled settings, Soft-Lock) are adapted from `lotlab-nrf52-keyboard` and `lot60-ble`.

## Source layout

| Path | Purpose |
| --- | --- |
| `src/main.c` | Main loop: 1 kHz scan, USB/BLE report routing, NV save scheduling, power state machine calls |
| `src/hal/clock.c` | 48 MHz HSE + PLL for USB; 16 MHz HSI (HSE, PLL, USB off, VOS scale 3) on battery |
| `src/hal/gpio.c` | Pin setup; every unused pin in analog mode (no leakage) |
| `src/hal/rtc_lpm.c` | LSI RTC wake-up timer and race-free STOP entry with per-row/column wake masks |
| `src/hal/uart_ble.c` | `USART1` driver and `WK_PIN` control |
| `src/hal/flash_store.c` | CRC32-checked, wear-levelled settings in flash sector 3 (21 × 772 B slots) with version migration |
| `src/hal/bootloader.c` | TinyUF2 entry and bootmagic (`ESC` / `9` at power-on) |
| `src/keyboard/matrix.c` | 5 × 15 scan, 5 ms per-key debounce, STOP wake configuration |
| `src/keyboard/keymap.c` | 5-layer Vial keymap, custom keycode table, consumer table, Soft-Lock unlock check, NV migration |
| `src/keyboard/power_save.c` | Power states and Soft-Lock state machine |
| `src/keyboard/led.c` | LED policy |
| `src/protocol/ble_bridge.c` | UART frames to the `nRF51822` |
| `src/protocol/usb_descriptors.c` | Keyboard + system + consumer HID, Vial Raw HID, console HID |
| `src/protocol/vial_hid.c` | VIA v9 / Vial v5 protocol and vendor `0xFD` commands |
| `vial/dk6064.vial.json` | Vial definition source (layouts, custom keycodes) |
| `tests/` | Host unit tests and Vial JSON checks |
| `../third_party/` | Shared CMSIS + TinyUSB (used by every board) |

## Power design

| Factor | Stock firmware | Custom firmware |
| --- | --- | --- |
| Idle time before STOP | ~9 s | 50 ms (`light_stop_ms`) |
| Clock on battery | 48 MHz HSE + PLL, USB block on | 16 MHz HSI, HSE/PLL/USB off |
| Long idle | Radio never put to sleep | After 300 s (`deep_sleep_sec`) `WK_PIN` goes LOW and the radio sleeps |
| LEDs on battery | ESC LED on while awake | Off (120 ms pulse on wake) |
| Unused pins | Pull-up / alternate function | Analog |
| Travel | Any key wakes everything | Soft-Lock: only `U` can wake the MCU |

Power states: `USB_ACTIVE`, `BLE_ACTIVE`, `BLE_LIGHT_STOP` (radio connected, MCU stopped), `BLE_DEEP_SLEEP` (radio asleep), `SOFT_LOCK`. The firmware never enters STOP while USB is connected or while a settings save is pending.

Battery life estimates and the optimisation backlog: [battery.md](./battery.md).

## Soft-Lock internals

- Entry: `Soft Lock` key or CLI `lock`. Empty reports are flushed, the ESC LED blinks twice, `WK_PIN` goes LOW.
- On battery only the `U` column is driven and only the `U` row (`PA2`, EXTI2) plus USB detect (`PC14`, EXTI14) can wake the MCU; every other matrix pin is analog.
- A `U` wake runs an 80 ms debounced scan that requires `Space + U`, no `H`/`J`, at most three keys. Otherwise it goes straight back to STOP.
- If `U` is held down (bag pressure) the MCU uses RTC-only STOP with back-off 2 → 4 → 8 → 16 → 30 s and never scans the matrix on RTC wakes.
- USB plug-in always unlocks. With USB connected, Soft-Lock only suppresses typing reports.

## Keycodes

### Custom keycodes (Vial **User** tab)

`USERnn = 0x5F80 + nn`. The order in `vial/dk6064.vial.json` must match `KC_USER_*` in `keymap.h` (checked by `make test`) and is **append-only** once released.

| Code | Name | Action |
| --- | --- | --- |
| `0x5F80`–`0x5F82` | BT_CH1..3 | Bluetooth channel 1–3 |
| `0x5F83` | RF_24G | 2.4 GHz |
| `0x5F84` | MODE_TOG | USB / wireless toggle |
| `0x5F85` | SOFT_LOCK | Soft-Lock |
| `0x5F86` | BT_UNPAIR | Unpair current channel |
| `0x5F87` | BT_PAIR | Re-pair (`0x73` in the Bluetooth report only) |
| `0x5F88` | BATT_Q | Battery query (`0x69` in the Bluetooth report only) |
| `0x5F89` | MAC_MCTL | Consumer `0x029F` |
| `0x5F8A` | MAC_LPAD | Consumer `0x02A0` |
| `0x5F8B` | MAC_SPOT | Consumer `0x0221` |
| `0x5F8C` | MAC_DICT | Consumer `0x00CF` |
| `0x5F8D` | MAC_DND | System Control `0x009B` (Generic Desktop page, "System Do Not Disturb") |
| `0x5F8E` | MAC_LOCK | `Ctrl + Cmd + Q` |
| `0x5F8F` | MAC_SHOT | `Shift + Cmd + 5` |

### Rules that prevent key conflicts

- Only HID keyboard usages `0x04–0xA4` (plus modifiers) are sent as keys. Vial codes `0xA5–0xBE` map to system/consumer usages (Calculator, Mail, browser keys, media, brightness, Eject `0x00B8`); anything else in `0xA5–0xFF` (including mouse keys) is dropped.
- Tap keys (`LT`, `MT`) and modifier combos only emit real key usages; `MT(Ctrl, Mute)` never sends a stray key.
- Keycode ranges do not overlap: `LT 0x4000` < `TO 0x5010` < `MO 0x5100` < `DF 0x5200` < `TG 0x5300` < `QK_BOOT 0x5C00` < `EE_CLR 0x5CDF` < `USER 0x5F80–0x5FBF` < `MT 0x6000`.
- `TO(x)` switches to layer x without changing the default layer; `DF(x)` changes the default layer until power-off.

## Settings storage (NV)

- Version 3. Holds power settings, LED flags, layout options and all 5 layers.
- Loading a v1/v2 slot converts legacy F14–F24 command keys to USER00–USER08 in every layer, fixes the ISO keys, and keeps everything else. The converted copy is written on the next save.
- Vial keymap writes are saved 300 ms after the last change (and before a bootloader jump).
