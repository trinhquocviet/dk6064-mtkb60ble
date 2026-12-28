# `firmware/common/stm32/src/app/`

## Purpose
Application layer split out of `main.c` (Single Responsibility). `main.c` keeps only boot and the superloop; each `app_*.c` file owns one concern and shares state through one context struct.

| File | Concern |
| --- | --- |
| `app/app.h` | `app_ctx_t`, `g_app`, `app_ps_ops`, all `app_*` prototypes |
| `app/app_ctx.c` | `g_app` storage, `app_ctx_init`, power-config sync, VBUS power-safety checks |
| `app/app_power_ops.c` | `power_save_ops_t` adapter (`app_ps_ops`) and Soft-Lock entry |
| `app/app_nv.c` | NV dirty tracking, save/compaction scheduling, factory reset, pre-reboot flush |
| `app/app_output.c` | USB/BLE report dispatch and radio commands |
| `app/app_hid.c` | TinyUSB callbacks, Raw HID request handling, `0xFD` telemetry |
| `app/app_actions.c` | Custom-key action events |
| `app/app_radio.c` | Radio info, confirm and update session: wakes and mutes the radio link, closes it on timeout or USB loss |

## Data Structures & Constants
- `app_ctx_t g_app`: every former `static s_*` variable of `main.c`, same names without the `s_` prefix (for example `s_km` is `g_app.km`). Zero-initialised in `.bss`; `app_ctx_init` sets the two non-zero defaults. `DEBUG_SYNTH_KEY` fields exist only in that build.
- `const power_save_ops_t app_ps_ops`: hardware hooks passed to `power_save_*` (dependency inversion: `power_save.c` never calls the HAL directly).

## Public Functions
| Function | Signature | Behavior |
| --- | --- | --- |
| `app_ctx_init` | `(void) -> void` | Sets the non-zero defaults of `g_app` (`nv_min_delay_ms = 300`, `last_ble_tx_pct = 0xFF`); first call in `main`. |
| `app_sync_ps_cfg_from_nv` | `(void) -> void` | Copies NV power settings into `g_app.ps_cfg` (`light_stop_ms` default `50`). |
| `app_vbus_is_power_safe` | `(bool vbus_now) -> bool` | True when VBUS is present or the last `vdda_mv` sample is at least `low_mv + 100 mV`. |
| `app_vbus_is_power_safe_fresh` | `(bool vbus_now) -> bool` | Returns true on VBUS; otherwise takes a fresh `adc_batt_sample_hw()` sample, then applies `app_vbus_is_power_safe(false)`. |
| `app_mark_nv_dirty` | `(uint32_t now_ms, bool fast) -> void` | Marks NV dirty; minimum save delay `300 ms`, or `30 ms` when `fast` (a pending delay only ever shortens). |
| `app_on_raw_rx` | `(const uint8_t buf[32]) -> void` | TinyUSB Raw HID RX callback; when no packet is pending, copies 32 B into `g_app.raw_rx_buf` and sets `raw_rx_pending` (later packets are dropped until it clears). |
| `app_on_usb_suspend` | `(bool suspended, bool remote_wakeup_en) -> void` | TinyUSB suspend/resume callback; intentionally empty (suspend state is read from TinyUSB by `power_save_tick`). |
| `app_on_usb_report_done` | `(uint8_t instance) -> void` | TinyUSB report-complete callback; sets `usb_report_done_flag`. |
| `app_ops_read_vbus_debounced` | `(void) -> bool` | `power_save_ops_t` hook: debounced `PC10` VBUS read. |
| `app_ops_set_usb_clock` | `(bool usb_48mhz) -> bool` | `power_save_ops_t` hook: `clock_enter_usb_48mhz()` for USB, else `clock_init_hsi_16mhz()` (keeps `OTG_FS` powered). |
| `app_ops_usb_start` | `(void) -> void` | `power_save_ops_t` hook: clears `usb_last_out`, then `usb_stack_start()`. |
| `app_ops_usb_stop` | `(void) -> void` | `power_save_ops_t` hook: `usb_stack_stop()` and clears `usb_last_out`. |
| `app_ops_usb_remote_wakeup` | `(void) -> void` | `power_save_ops_t` hook: `tud_remote_wakeup()`. |
| `app_ops_send_all_keys_up` | `(bool is_usb) -> void` | `power_save_ops_t` hook: sends empty keyboard/consumer/system reports on the USB or BLE path. |
| `app_ops_flush_outgoing_reports` | `(bool was_usb) -> void` | `power_save_ops_t` hook: releases held keys, cancels the boot hold and resets last-out on a transport switch. For BLE it also cancels a running reconnect queue (`AUD-193`). |
| `app_ops_send_battery` | `(void) -> void` | `power_save_ops_t` hook: sends `batt.pct` to the radio and records it in `last_ble_tx_pct`. |
| `app_ops_check_unlock_combo` | `(uint32_t debounce_ms) -> bool` | `power_save_ops_t` hook: Space+U soft-lock unlock scan. |
| `app_ops_on_ble_reconnect_start` | `(void) -> void` | `power_save_ops_t` hook: `ble_bridge_reconnect_begin` (`BLE_RECONNECT_T_RECONNECT_MS`) unless in 2.4G mode. |
| `app_ops_accumulate_coulomb` | `(uint8_t tier, uint32_t dt_ms) -> void` | `power_save_ops_t` hook: adds tier drain to the coulomb counter. |
| `app_ops_stop_masked` | `(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake, bool vbus_expected_high, uint8_t row_mask, uint16_t col_mask) -> uint32_t` | `power_save_ops_t` hook: STOP with matrix wake masks, optional RTC and UART-RX wake; returns elapsed ms. |
| `app_ops_stop_ms` | `(uint16_t wakeup_ms, bool vbus_expected_high, uint8_t row_mask, uint16_t col_mask) -> uint32_t` | `power_save_ops_t` hook: short timed STOP (Light STOP). |
| `app_ops_stop_usb_suspend` | `(void) -> uint32_t` | `power_save_ops_t` hook: STOP while USB is suspended (`S7a`). |
| `app_enter_soft_lock_clean` | `(void) -> void` | Stops the LED test and blink, cancels the 2.4G reply window, turns LEDs off, then `power_save_enter_soft_lock` with `app_ps_ops`. |
| `app_send_ble_cmd_waking` | `(uint8_t cmd) -> void` | Wakes the radio (`WK` pin) and sends one bridge command. |
| `app_request_ble_name_waking` | `(uint8_t op, const uint8_t name[16]) -> void` | Same wake and sleep sequence (`app_radio_wake` / `app_radio_release`) around `ble_bridge_request_name`. |
| `app_radio_wake`, `app_radio_release` | `(void) -> bool`, `(bool was_high) -> void` | Raise `WK` and wait for the radio (returns the old level); flush the UART and let the radio sleep again whenever `!was_high && !g_app.pwr.wk_pin_high` (covers USB active and `SOFT_LOCK` in `FORCE_BLE` on USB). |
| `app_radio_request` | `(const vial_actions_t *act, uint32_t now_ms) -> void` | Runs one `0xFD 0x13` request. Opening sends the enter-loader frame, then mutes all other radio frames. |
| `app_radio_poll` | `(uint32_t now_ms, bool vbus_now) -> bool` | Main loop: `true` while the link owns the UART. Closes it without VBUS or after 10 s without a host request; then unmutes and queries the radio again. |
| `app_send_ble_channel_key_cmd` | `(uint8_t cmd) -> void` | BT1-3 / PAIR / 2.4G key: forces the wireless path, clears last reports, swallows held keys, sends the command. |
| `app_perform_factory_reset` | `(bool vbus_now) -> void` | Restores NV defaults and resets keymap state; erases and saves only when power is safe, else marks NV dirty with a pending retry. |
| `app_flush_nv_before_reboot` | `(bool vbus_now) -> void` | Saves dirty NV before a bootloader jump when a free slot exists (no compaction erase) or power is safe. |
| `app_service_nv_persistence` | `(uint32_t now_ms, bool vbus_now, bool matrix_idle_300ms, bool matrix_idle_1s) -> bool` | Idle-gated NV save (`300 ms` idle, `3 s` ceiling, `5 s` retry) and compaction (`1 s` idle, `60 s` retry); returns true while work is pending. |
| `app_build_vial_telemetry` | `(uint32_t now_ms, vial_telemetry_view_t *view) -> void` | Fills the `0xFD` telemetry view (battery, matrix, BLE percent). |
| `app_dispatch_keyboard_output` | `(const keymap_output_t *out, uint32_t now_ms) -> void` | Sends the keymap output on USB or BLE with per-field change tracking; blocked in Soft-Lock. |
| `app_handle_keymap_action_event` | `(uint16_t action_ev, uint32_t now_ms, bool vbus_now) -> void` | Runs custom-key actions (mode toggle, BT1-3, PAIR, 2.4G, battery query, LOCK, NKRO toggle, factory reset; `KC_USER_HOST_TOG` is a no-op since VIA/Vial is selected at build time). |
| `app_process_raw_hid_request` | `(uint32_t now_ms, bool vbus_now) -> bool` | Handles one pending Raw HID packet through `vial_hid_process` and applies its side requests; `req_bootloader` / `req_reboot` set `boot_jump_pending` (+30 ms) and `boot_jump_to_app` (reboot only). |

## Notes
- One global context instead of file-local statics lets the compiler address all state from one base register: the image shrank from `48,032 B` to `47,612 B` (`47,628 B` after the version change) with no behavior change (host tests and docs gates unchanged).
- `boot_jump_to_app`: when the pending jump fires, `main` calls `bootloader_reset_app()` instead of `bootloader_jump_uf2()`; the `QK_BOOT` hold clears it.
- Not re-entrant; only the superloop and TinyUSB callbacks (same thread, `tud_task`) touch `g_app`, except `raw_rx_pending` which stays `volatile`.
- Encapsulation (`AUD-188`): the 11 `app_ops_*` callbacks referenced only by `app_ps_ops` in `app_power_ops.c` and `app_build_vial_telemetry` in `app_hid.c` are `static` file-local helpers (not exported in `app.h`).
