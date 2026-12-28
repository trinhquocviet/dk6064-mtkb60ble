# `firmware/common/stm32/src/keyboard/power_save.c` & `power_save.h`

## Purpose
Host-testable 6-state / 5-tier dual-mode USB + BLE power manager driving scenarios `S1..S7b`: USB active (`48 MHz` PLL), USB host suspend (`<= 300 uA` 3.3 V rail `PWR_STATE_USB_SUSPENDED` vs `FORCE_BLE` BLE-only suspend), BLE active (`16 MHz` HSI), BLE Light STOP (`50 ms` idle), BLE Deep Sleep (`300 s` idle -> `LSI` recal + `BLE_RECONNECTING`), Soft-Lock (`Space+U` + crushed-key exponential RTC backoff + `MODE-BLE` USB `PA15` sleep edge fix), progress-based `5 s` non-matrix watchdog across active and suspended states, per-switch `10 min` stuck-key `25 Hz` row polling, and full-tier Coulomb accounting.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `POWER_SAVE_RF24_REPLY_MS` | `1500UL` | Reply window (`1500 ms`) for the 2.4G `FD 05` request; `FD 03 03 FF` ack needed before it elapses. Keeps STOP blocked while pending. |
| `USB_REMOTE_WAKE_TIMEOUT_MS` | `50U` | Window (`50 ms`) waiting for host resume after `usb_remote_wakeup()` before re-entering `PWR_STATE_USB_SUSPENDED` at `16 MHz` |
| `pwr_state_t` | `enum` | `PWR_STATE_USB_ACTIVE`, `PWR_STATE_USB_SUSPENDED`, `PWR_STATE_BLE_ACTIVE`, `PWR_STATE_BLE_LIGHT_STOP`, `PWR_STATE_BLE_DEEP_SLEEP`, `PWR_STATE_SOFT_LOCK` |
| `transport_override_t` | `enum` | `TRANSPORT_AUTO`, `TRANSPORT_FORCE_USB`, `TRANSPORT_FORCE_BLE` |
| `power_save_cfg_t` | `struct` | `{ light_stop_ms, deep_sleep_sec, ble_wake_ms, arm_uart_rx_wake }` |
| `power_save_ops_t` | `struct` | Dependency-injected HAL/transport callbacks (`bool (*set_usb_clock)(bool)`, `usb_start/stop`, `usb_remote_wakeup`, `set_wk_pin`, `sleep_wk_pin`, `flush_uart_tx`, `flush_outgoing_reports`, `send_all_keys_up`, `stop_masked(arm_rtc, sec, uart_wake, vbus_high, rm, cm)`, `stop_ms(ms, vbus_high, rm, cm)`, `stop_usb_suspend`, `get_last_stop_elapsed_ms`, `read_vbus_debounced`, `recalibrate_lsi`, `check_unlock_combo`, `on_ble_reconnect_start`, `accumulate_coulomb`) |
| `power_save_inputs_t`, `power_save_tick_out_t` | `struct` | Per-tick VBUS/suspend/matrix (`active_row_mask`, `matrix_bits[MATRIX_ROWS]`)/progress inputs plus `usb_resume_signal` (awake `EXTI18` resume latch: in `USB_SUSPENDED` with debounced VBUS, restores `48 MHz` and enters `USB_ACTIVE` under the `remote_wake_pending` timeout so a spurious edge re-suspends) and watchdog/stuck/wakeup/`usb_charge_stop_ms` outputs; `indicate_active` is set on Soft-Lock unlock (hold, USB plug exit) and BLE Deep Sleep wake, never on Light STOP wakes or USB resume (`AUD-159`) |
| `power_save_ctx_t` | `struct` | State, transport flags, `remote_wake_pending`, `remote_wake_attempted`, `remote_wake_ms`, `last_coulomb_ms`, per-switch `held_prev`/`stuck_bits`/`key_held_since_ms`, telemetry counters (`stop_count`, `deep_sleep_count`, `forced_sleep_count`, `spurious_wake_count`, `soft_lock_count`, `stuck_release_count`), and backoff/stuck-row masks |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `power_save_init` | `(ctx, cfg, vbus_present, now_ms, ops) -> void` | Initializes context and enters `S1` (`USB_ACTIVE`, `48 MHz`, `PA15` LOW) or `S2` (`BLE_ACTIVE`, `16 MHz`, `PA15` HIGH, `FD 0D`). |
| `power_save_set_override` | `(ctx, cfg, ovr, ops) -> void` | Updates transport override (RAM-only, not stored in NV: every reset starts in `AUTO`; `FORCE_USB` auto-clears to `AUTO` when unplugged) and flushes outgoing reports before switching transport; leaves `USB` at `16 MHz` if host is suspended. |
| `power_save_toggle_manual` | `(ctx, cfg, ops) -> void` | Toggles `USB <-> BLE` (`S5`) while plugged into USB cable without shutting down WebHID or USB charging. |
| `power_save_enter_soft_lock` | `(ctx, ops) -> void` | Flushes outgoing reports, flushes UART TX, waits `20 ms`, pulses `PA15` `HIGH -> LOW` (`50 ms`), sleeps BLE radio (`S6`) on both battery and USB+`MODE-BLE`, clears stuck tracking, and arms `Space+U` swallow-until-release. |
| `power_save_exit_soft_lock` | `(ctx, cfg, ops, swallow_release) -> void` | Restores transport and Soft-Lock backoff state while optionally swallowing unlock-combo release. |
| `power_save_set_ble_reconnecting` | `(ctx, reconnecting) -> void` | Sets or clears `ctx->ble_reconnecting` when link status hint arrives or reconnect window expires. |
| `power_save_rf24_window_t` | `struct` | `{ pending, forced, prev, start_ms }` 2.4G reply window state owned by the app context (`g_app.rf24_win`). |
| `power_save_rf24_action_t` | `struct` | `{ failed, restore, to }` result of `power_save_rf24_window_poll`: `failed` blinks LED, `restore` applies `to` through `power_save_set_override`. |
| `power_save_rf24_window_open` | `(w, forced, current, now_ms) -> void` | Starts or restarts the window. Saves `forced`/`prev` only when not already pending (double press keeps the first saved override). |
| `power_save_rf24_window_cancel` | `(w) -> void` | Clears `pending` (BT1-3, MODE, LOCK, Vial override, VBUS plug/unplug). |
| `power_save_rf24_window_poll` | `(w, ack, now_ms) -> power_save_rf24_action_t` | Pure decision: ack clears pending with no action; not pending gives no action (late ack moves nothing); elapsed `< POWER_SAVE_RF24_REPLY_MS` gives no action; timeout clears pending and returns `failed`, `restore = forced`, `to = prev`. |
| `power_save_tick` | `(ctx, cfg, in, ops, out) -> bool` | Drives Soft-Lock (exponential `2..30 s` Analog backoff on crushed key, debounced VBUS exit check), VBUS hot-plug/unplug (`S3`/`S4`), USB Suspend (`S7a` `set_usb_clock(true)` before `usb_remote_wakeup()`, one remote wakeup per key edge/`remote_wake_attempted`, `50 ms` ignored-wakeup re-suspend, shared `5 s` watchdog, debounced `WAKE_SRC_USB` check; `S7b` `FORCE_BLE` `vbus_high = true` STOP + Deep Sleep `WK_PIN` recovery), progress-based `5 s` non-matrix watchdog (using `effective_key_held`), per-switch `10 min` stuck-key release (`allow_stop`-gated, defers `send_all_keys_up` while another non-stuck key is held, keeps `effective_held = any_key_held` when no explicit/valid row bits exist) + `40 ms` masked-row poll, `T0 -> T1 -> T2` (`flush_uart_tx -> delay_ms(20) -> sleep_wk_pin(50)`) -> `BLE_RECONNECTING` state/callback flag, battery-only Coulomb drain accumulation (skipping all drain whenever `usb_vbus_present` is `true`), and `usb_charge_stop_ms` reporting for USB-plugged STOP intervals (`S7a`/`S7b`). |

## Hardware Registers & Notes
- Pure host-testable C11 with zero hardware register accesses (`power_save_ops_t` abstraction).
- USB suspend flushes reports only when USB is the active transport (`AUD-192`): in `FORCE_BLE` a suspending USB host no longer resets the keys held for the BLE host.
- `set_usb_clock(false)` during `PWR_STATE_USB_SUSPENDED` drops `SYSCLK` to `16 MHz` HSI without gating `OTGFSEN` or `GCCFG`, preserving the D+ pull-up on `PA12` so host suspend/resume remains intact; `set_usb_clock(true)` runs strictly before `usb_remote_wakeup()` so `48 MHz` `OTG_FS` PHY clock is active during K-state signaling.
- Guaranteed sequencing for `MODE-BLE` Soft-Lock (`S6`) and `T1 -> T2` Deep Sleep: `flush_uart_tx() -> delay_ms(20) -> sleep_wk_pin(50)` eliminates UART TX wakeup races on `PA9` (`S6` also runs `flush_outgoing_reports()` beforehand).
- USB-suspend STOP `WAKE_SRC_USB` with debounced VBUS (`AUD-104`): restores `48 MHz`, enters `USB_ACTIVE`, and arms `remote_wake_pending` like the awake `usb_resume_signal` path, so a spurious wake (host still suspended) re-suspends with clock off after `USB_REMOTE_WAKE_TIMEOUT_MS` (`50 ms`) and later held keys can still trigger remote wakeup.

## AUD-142 and AUD-146 additions

| Symbol | Signature / value | Purpose |
| --- | --- | --- |
| `power_save_channel_key_needs_ble` | `(const power_save_ctx_t *ctx) -> bool` | True when a BT1-3 or PAIR key must first force BLE: not soft-locked, VBUS present, override not `FORCE_BLE` (`AUD-142`). |
| `POWER_SAVE_UNLOCK_HOLD_MS` | `3000UL` | Continuous Space+U hold to leave soft lock (`AUD-146`). |
| `POWER_SAVE_UNLOCK_BOUNCE_MS` | `20UL` | Release gap tolerated as contact bounce; longer release gives up back to STOP. |
| `POWER_SAVE_UNLOCK_SETTLE_MS` | `20UL` | Grace after the hold starts before the first debounced sample must be held (`AUD-146`). |
| `POWER_SAVE_UNLOCK_WINDOW_MS` | `500UL` | Awake time after a key wake in which the second unlock key may land; the hold starts when `unlock_combo_now` turns true, and the window expiring without it counts one crush (`AUD-157`). |
| `POWER_SAVE_UNLOCK_CHECK_RTC_MS` | `20UL` | Blocking combo check length on an RTC wake; the hold starts at its end. |
| `power_save_hold_t` | `IDLE`, `WAIT`, `UNLOCK`, `GIVE_UP` | Result of one unlock-hold sample. |
| `power_save_unlock_hold_start` | `(power_save_ctx_t *ctx, uint32_t now_ms) -> void` | Starts the hold at `now_ms` (the tick where the combo is first seen). `last` is set to `now + 20 ms` so the first debounced sample may lag (`AUD-146`). |
| `power_save_unlock_hold_step` | `(power_save_ctx_t *ctx, bool held, uint32_t now_ms) -> power_save_hold_t` | Per-tick sample with signed elapsed time: `UNLOCK` at 3000 ms held after start; `GIVE_UP` after a release longer than 20 ms. |
| `power_save_action_blocked` | `(const power_save_ctx_t *ctx) -> bool` | True while `PWR_STATE_SOFT_LOCK`: no action events, no boot hold (`AUD-150`). |
| `power_save_output_blocked` | `(const power_save_ctx_t *ctx) -> bool` | True while soft-locked or while the post-unlock swallow is active: no keyboard, consumer or system output on USB or BLE (`AUD-150`). |

- Active indicator (`AUD-159`): `power_save` sets `out->indicate_active = true` with `out->indicate_ms = LED_ACTIVE_INDICATION_MS` (`5000 ms`) on Soft-Lock unlock and `LED_WAKE_INDICATION_MS` (`1500 ms`) on BLE Deep Sleep wake (cold boot keeps `5000 ms`). `main.c` counts a running LED pattern as forward progress (`led_is_blinking()`), so the 5000 ms no-progress watchdog cannot fire during it; the pattern keeps the MCU awake (keep-awake) until it ends.
- Soft-lock exit has no blocking wait: `finish_soft_lock_unlock` sets `soft_lock_swallow_until_release`, which keeps keys held at unlock from reaching the host until release.
- VBUS-present path samples the hold without blocking (`tud_task` keeps running). Battery path keeps the MCU awake with `WAIT` (no STOP) while held; a give-up falls through to the existing STOP path and increments `spurious_wake_count` / `soft_lock_consec_crushed`. The plug-in (`WAKE_SRC_USB`) exit is unchanged.
- Battery key wake (`AUD-157`): no blocking check. The MCU stays awake for `POWER_SAVE_UNLOCK_WINDOW_MS` (`unlock_window_active`, `unlock_window_end_ms`, signed compare, awake time only since `millis()` is frozen in STOP). A combo inside the window starts the hold on that tick. An expired window counts one crush and goes to key-armed STOP; RTC backoff (`2..30 s`, doubling) starts only at `soft_lock_consec_crushed >= 2`, so a held stuck key bounds drain. Any tick with both unlock keys released resets `soft_lock_consec_crushed` and `soft_lock_backoff_sec` from that tick's inputs. The RTC wake check (`POWER_SAVE_UNLOCK_CHECK_RTC_MS`) no longer clears the count from pre-STOP inputs.
- Progressive idle (`slow_idle_sec`): with `cfg->slow_idle_sec > 0` and below `deep_sleep_sec`, the no-key STOP is split. T1a (`light_stop_ms` .. `slow_idle_sec`) keeps the fast BLE link. At `slow_idle_sec` the MCU wakes once, calls `ops->set_ble_relaxed(true)` (`ble_bridge_send_idle_mode`, `FD 15 01 A4 FF`, `ctx->ble_relaxed = true`) and stops again for `deep_sleep_sec - slow_idle_sec`. A key wake in T1b calls `set_ble_relaxed(false)` first. Expiry enters deep sleep (`PA15` LOW) and clears `ble_relaxed` without a frame. `slow_idle_sec == 0` or `>= deep_sleep_sec` disables T1b. The frame result is not acknowledged: a lost restore frame is corrected by the next key report on the nRF51.
- `slow_idle_sec` is build-time only (`SLOW_IDLE_SEC_DEFAULT`, `board.h`). `app_sync_ps_cfg_from_nv` overwrites `nv.slow_idle_sec` with the constant on every sync, so NV records saved by older firmware (reserved bytes zero) get T1b without migration. The STM32 and the nRF51 images must be updated together: an older nRF51 image treats `FD 15` as an unknown frame.
