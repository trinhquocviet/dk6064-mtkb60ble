# `firmware/common/stm32/src/protocol/vial_hid.c` & `vial_hid.h`

## Purpose
32-byte Raw HID (`0xFF60 / 0x61`) dispatcher supporting a mutually exclusive build-time configurator selected via `firmware/common/stm32/config.mk` (`ENABLE_VIAL=1 ENABLE_VIA=0` default: VIA `0x0009` + Vial v6 `0xFE 0x00..0x0D` with XZ definition, QMK Settings, Dynamic Entries; or `ENABLE_VIAL=0 ENABLE_VIA=1`: VIA 13 `0x000D` with VIA matrix offset and Vial definition/settings/dynamic handlers compiled out), plus security unlock (`0xFE 0x05..0x08`) and Vendor diagnostics (`0xFD 0x01..0xB1`).

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `VIAL_UNLOCK_TIMEOUT_MS`, `VIAL_UNLOCK_HOLD_MS`, `VIAL_UNLOCK_ATTEMPT_TIMEOUT_MS`, `VIAL_UNLOCK_COUNTER_MAX` | Constants | `60000UL` (`60 s` inactivity auto-relock), `2000UL` (`2 s` continuous unlock hold), `10000UL` (`10 s` abandoned attempt expiry), `20U` progress steps |
| `VIAL_LOCAL_UNLOCK_CHORD_STARTED`, `VIAL_LOCAL_UNLOCK_TRIGGERED` | Constants | `0x01U` / `0x02U` bit flags returned by `vial_hid_poll_local_unlock` in VIA builds (`ENABLE_VIA=1`) |
| `FW_GIT_HASH` | Macro | 8-character ASCII build hash reported in `0xFD 0x10` (defaults to `"00000000"`) |
| `VIAL_RADIO_INFO`, `VIAL_RADIO_OPEN`, `VIAL_RADIO_CONFIRM`, `VIAL_RADIO_SEND`, `VIAL_RADIO_CLOSE`, `VIAL_RADIO_NONE`, `VIAL_RADIO_POLL` | Constants | `0xFD 0x13` operations `0..4`; `0xFE` = no request; `0xFF` = read the link state |
| `vial_telemetry_view_t` | `struct` | Read-only live snapshot passed to HID handler (`uptime_ms`, `sysclk_mhz`, `matrix_bits[5]`, `ble_tx_frames`, `uart_rx_total`, `uart_last_rx[16]`, `uart_last_rx_len`, `nv_slots_used`, `batt_pct`, `batt_vdda_mv`, `batt_vref_raw`, `batt_sample_count`, `last_ble_tx_pct`, `batt_calibrated`, `fault`, `ble_name_known`, `ble_name[16]`) |
| `vial_actions_t` | `struct` | Deferred side-effect requests emitted by HID handler (`req_save_nv`, `req_save_nv_deferred`, `req_factory_reset`, `req_bootloader`, `req_reboot`, `req_identify`, `req_set_override`, `override_val`, `req_ble_cmd`, `ble_cmd`, `req_ble_name`, `ble_name_op`, `ble_name[16]`, `req_soft_lock`, `req_batt_sample`, `req_led_test`, `led_test_mask`, `led_test_ms`, plus `#ifdef DEBUG_SYNTH_KEY` `req_synth_key`/`synth_*`) |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `vial_hid_init` | `(void) -> void` | Initializes unlock state to **RAM-only locked** (`unlocked = false`). |
| `vial_hid_force_lock` | `(void) -> void` | Immediately locks Vial security state (called on `0xFE 0x08`, `tud_mount_cb`, `tud_suspend_cb`, `tud_umount_cb`, `usb_stack_stop`, and `WP-05` `PC10` loss). |
| `vial_hid_tick` | `(uint32_t now_ms) -> void` | Enforces `60 s` inactivity auto-relock and `10 s` abandoned unlock-attempt expiry (`WP-05` invokes every superloop). |
| `vial_hid_is_unlocked`, `vial_hid_is_unlocked_at` | `(void) -> bool` / `(uint32_t now_ms) -> bool` | Read current RAM-only unlock state (`_at` evaluates `vial_hid_tick(now_ms)` first so stale unlock never outlives `60 s`). |
| `vial_hid_poll_local_unlock` | `(const uint16_t matrix_bits[MATRIX_ROWS], bool usb_allowed, uint32_t now_ms) -> uint8_t` | Compiled under `#if ENABLE_VIA` only. Tracks an exact 2-key continuous hold on `(UNLOCK_ROW_0, UNLOCK_COL_0) + (UNLOCK_ROW_1, UNLOCK_COL_1)` while `usb_allowed` is true; returns `VIAL_LOCAL_UNLOCK_CHORD_STARTED` on hold start and `VIAL_LOCAL_UNLOCK_TRIGGERED` after `2000 ms` (unlocking via shared `unlock_now(now_ms)`, clearing any `0xFE 0x06` attempt, and requiring full release of both keys to re-arm across `vial_hid_force_lock()` or 60 s expiry). |
| `vial_hid_process_packet` | `(const uint8_t rx[32], uint8_t tx[32], mtkb60ble_nv_config_t *nv_cfg, const power_save_ctx_t *pwr, const vial_telemetry_view_t *view, vial_actions_t *actions) -> void` | Dispatches VIA (`0x01..0x13`), Vial (`0xFE 0x00..0x0D`), and Vendor (`0xFD 0x01..0xB0`). |

## Wire Contract & Security Gate
- **Unlock Combo**: `0xFE 0x05` reports `(0,0) + (2,13)`. `0xFE 0x06`/`0x07` tracks continuous `(0,0) + (2,13)` hold for `2000 ms` (`counter` `20..0`, resets on release, expires `10 s` after last poll). In VIA builds (`ENABLE_VIA=1`), `vial_hid_poll_local_unlock` additionally supports local USB hold unlock without host polling (`usevia.app` has no unlock dialog), and unlocked `0x02 0x03` matrix tester polls refresh the `60 s` idle relock deadline.
- **Build-Time Configurator Gate (`ENABLE_VIAL` vs `ENABLE_VIA`)**: `0x01` returns `VIA_PROTO_VIAL_MODE` (`0x0009`) in Vial builds or `VIA_PROTO_VIA_MODE` (`0x000D`) in VIA builds; `0x02 0x03` uses Vial (`tx[2..]`) or VIA 13 (`rx[2]` row offset -> `tx[3..]`) layout accordingly. In VIA builds (`ENABLE_VIA=1`), `vial_def.h` (`vial_def_xz`), `handle_qmk_settings`, `handle_dynamic_entry`, and `0xFE 0x00..0x04 / 0x09..0x0D` are compiled out and reply all `0xFF`, while `0xFE 0x05..0x08` unlock remains active for `kbdctl.py`. `0xFD 0x11` read (`rx[2]=0xFF`) reports the compiled mode (`0` Vial, `1` VIA); writes are always rejected (`0xFF`).
- **Locked Gate (`unlocked == false`)**: returns `tx[0] = 0xFF` on `0x02 0x03` (`SWITCH_MATRIX_STATE`), `0x0A` (`EEPROM_RESET`), `0x0B` (`BOOTLOADER_JUMP`), `0x0F` (`MACRO_SET_BUFFER`), `0x10` (`MACRO_RESET`), storing `QK_BOOT`/`QK_CLEAR_EEPROM` via `0x05`/`0x13`/`0xFE 0x0D`, `0xFD 0x02` writes (`0xFF` query stays open), `0xFD 0x03`, `0xFD 0x04`, `0xFD 0x05`, `0xFD 0x07`, `0xFD 0x0A`, `0xFD 0x0C`, `0xFD 0x12` set (`op 1`; both reads stay open), `0xFD 0x13` open, confirm and send, and `0xFD 0xB0`/`0xB1`. Read-only `0xFD 0x01/0x06/0x08/0x09/0x10/0x11(0xFF)` stay open.
- **Dynamic Key Override Set (`0xFE 0x0D op=0x06`)**: rejects (`tx[0] = 0xFF`) unsupported layer/action/Tap-Dance/Macro/Alt-Repeat `replacement` keycodes outside `{KC_NO, 0x0004..0x00C2, 0x00E0..0x00E7, valid QK_MODS (low 0x04..0xA4 | 0xE0..0xE7), QK_GRAVE_ESC, KC_USER_MAC_MCTL..KC_USER_MAC_SHOT}`.
- **Vendor `0xFD 0x01/0x02/0x03`**: `0x01` returns power state, flags, `override`, `sysclk_mhz`, `led_flags`, `last_wake_src`, `nv_slots_used`, timers, `stop_count`, `deep_sleep_count`, `forced_sleep_count`, `ble_tx_frames`, and `uart_rx_total` (`uptime_ms` comes from `0x02 0x01`); `0x02` reads/sets transport override; `0x03` writes power/LED/debounce config.
- **BLE Allowlist (`0xFD 0x04`)**: permits ONLY `{0x04, 0x07, 0x08, 0x09, 0x0A}` and hard-rejects `0x0E`.
- **Debug Synthetic Key (`0xFD 0x05`)**: compiled ONLY under `#ifdef DEBUG_SYNTH_KEY` and requires unlock; returns `0xFF` in release builds.
- **QMK Settings (`0xFE 0x09..0x0C`)**: exact sorted QSIDs `1` (`1 B`, all 8 bits stored), `2` (`2 B`), `7` (`2 B`), `8` (`1 B`, all 8 bits stored), `21` (`4 B`, NKRO at `bit7`; remaining bits stored losslessly without runtime keymap effect), `22` (`1 B`), syncing `QSID 8 bit0 <-> QSID 22`.
- `0xFD 0xB1` (MTKB60BLE `2.1.0`+, DK6064 `2.0.0`+): restart the application. Same unlock gate as `0xFD 0xB0`; locked -> `tx[0] = 0xFF`; unlocked -> header echo `FD B1 00` and `req_reboot` (main flushes NV and reports, then `bootloader_reset_app()`).
- `0xFD 0x13 <op>` radio version and update (same versions as `0xFD 0x12`). Requests are asynchronous: send one, then poll with `0xFF`.
  - `00` ask the radio for its version; `04` close the link; both open without unlock.
  - `01` open the link to the radio loader, `02` confirm a new image: need the Vial unlock and USB power.
  - `03 <type> <len> <payload>` send one loader message (types 2..5, up to 26 bytes): needs the unlock and an open link.
  - `FF` reply: `[3]` link state, `[4]` answer type, `[5]` answer length, `[6..21]` answer, `[22]` version known, `[23..27]` board ID, major, minor, patch, image state.
- `0xFD 0x12` BLE device name (DK6064 `2.1.0`+, MTKB60BLE `2.2.0`+). The radio owns the name, so requests are asynchronous:
  - `FD 12 FF`: cached answer. Reply `FD 12 00 <known> <name[16]>`; `known = 0` until the radio has answered the last request.
  - `FD 12 00`: ask the radio for the stored name. No unlock.
  - `FD 12 01 <len> <name>`: store a name (`len 0..16`, `0` = default). Needs unlock. Bytes below `0x20`, `0x7F` and above `0xF4` are rejected.
  - Both requests wake a sleeping radio and send it back to sleep, which blocks the main loop for about 100 ms. The host then polls `FD 12 FF`. No answer within 1 s means the radio firmware is too old.
  - The host must check UTF-8 validity; the firmware only checks byte ranges.
