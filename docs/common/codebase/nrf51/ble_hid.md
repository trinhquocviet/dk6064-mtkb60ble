# `firmware/common/nrf51/src/ble_hid.c` & `ble_hid.h`

## Purpose
Nordic `S130 v2.0.1` BLE Peripheral HID over GATT (HOGP) implementation providing 3-host multi-channel identity (`BOARD_NAME` + `-1..3`, `MTKB60BLE-1..3` on MTKB60BLE), DIS (`0x180A`), BAS (`0x180F`), HIDS (`0x1812`: 6KRO Keyboard + LED Output, 16-bit System Control, 16-bit Consumer Control, Boot Keyboard), Just Works Legacy Pairing with LTK + `sys_attr` persistence, fast/slow advertising, `FD 02 <ch> FF` link-ready hints, `FD 01 01/02 FF` Caps sync, and clean pre-sleep teardown.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `nrf_nvic_state` | `nrf_nvic_state_t` | Global SoftDevice NVIC state required by `nrf_nvic.h` |
| `ADV_INTERVAL_FAST`, `ADV_TIMEOUT_FAST_S` | `0x0020U` (`20 ms`), `30U` s | Fast reconnect/pairing advertising phase |
| `ADV_INTERVAL_SLOW`, `ADV_TIMEOUT_SLOW_S` | `0x00F4U` (`152.5 ms`), `150U` s | Power-saving fallback advertising before idle (`ADV_ST_OFF`) |
| `POLICY_PPCP_MIN_CONN_INT`, `POLICY_PPCP_MAX_CONN_INT`, `POLICY_PPCP_SLAVE_LATENCY`, `POLICY_PPCP_CONN_SUP_TIMEOUT` (`policy.h`) | `6` (`7.5 ms`), `12` (`15 ms`), `20`, `400` (`4.0 s`) | Preferred connection parameters (AUD-148: latency `6` to `20`). Supervision check `policy_conn_params_valid`: `timeout x 4 > (latency + 1) x max_int` (`4000 ms > 2 x 21 x 15 ms`). The only update we request is `sd_ble_gap_conn_param_update(conn, 0)` once per link (`s_conn_param_sent`). A peer `CONN_PARAM_UPDATE_REQUEST` is passed back unchanged and is not clamped; a rejected request is not retried. |
| `s_hid_report_map` | `const uint8_t[]` | Composite HID descriptor: Report ID 1 (8 B 6KRO Keyboard + 1 B LED Out), Report ID 2 (16-bit System Control `0..0xB7`), Report ID 3 (16-bit Consumer Control `0..0x3FF`) |
| `s_sd_enabled`, `s_link_encrypted`, `s_peer_bonded` | `bool` | SoftDevice-enabled flag (`sd_nvic_*` guard) and link authentication/bond gates preventing unencrypted CCCD/`sys_attr` leakage and premature `FD 02` |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `ble_hid_init` | `void -> void` | Calls `sd_softdevice_enable()` (`NRF_CLOCK_LF_SRC_RC`, `rc_ctiv=16`, `rc_temp_ctiv=2`), sets `s_sd_enabled`, disables DCDC (`NRF_POWER_DCDC_DISABLE`), sets `NRF_POWER_MODE_LOWPWR`, enables `SWI2_IRQn` at priority `3`, enables BLE (`1` peripheral link, verifies `app_ram_base <= 0x20002080`), sets TX power `0 dBm`, appearance `961`, PPCP, channel identity/adv data, registers DIS/BAS/HIDS, resets via `sd_nvic_SystemReset()` on Thread-mode init errors, and starts fast advertising. |
| `ble_hid_poll_events` | `void -> void` | Drains `sd_ble_evt_get()` and `sd_evt_get()`, dispatches flash events to `bond_store_on_sys_evt()`, tracks `s_peer_bonded`/`s_link_encrypted` (gating `sys_attr` save/restore and `FD 02`, gating `kdist_peer.id` on peer request, checking `sd_ble_gap_sec_params_reply()`), resets `0x2A4E` Protocol Mode to `1` on connect, handles Caps Lock output writes, and retries pending notifications on `BLE_EVT_TX_COMPLETE`. |
| `ble_hid_handle_cmd` | `(const uart_cmd_t *cmd) -> void` | Dispatches decoded UART commands: sends 6KRO/Consumer/System HID notifications (with 1-deep pending retry on `BLE_ERROR_NO_TX_PACKETS`), updates BAS battery %, unpairs active slot (`0x04`), switches channel `0..2` (`0x07..0x09` + `FD 03 <ch> FF`), or answers `0x10` mode/Caps query. |
| `ble_hid_tick_led` | `void -> uint32_t` | Drives non-blocking `LCTRL` LED blink (`100/400 ms` fast, `50/950 ms` slow, OFF when connected/idle) and returns remaining ticks until next toggle (`0` if steady). |
| `ble_hid_prepare_sleep` | `void -> void` | Stops advertising, turns LED OFF, saves `sys_attr`, disconnects any active BLE link cleanly (bounded `150 ms` event wait), and flushes pending `bond_store` flash writes (bounded `250 ms` wait). |
| `ble_hid_resume_from_abort` | `void -> void` | Clears sleep flag and restarts fast advertising if `PA15` rose during final System OFF commit. |
| `ble_hid_is_connected`, `ble_hid_is_sd_enabled` | `void -> bool` | True when `s_conn_handle != BLE_CONN_HANDLE_INVALID`, and true once `sd_softdevice_enable()` has succeeded. |
| `SWI2_IRQHandler` | `void -> void` | SoftDevice event wakeup interrupt handler (returns to main loop for `ble_hid_poll_events()`). |

## Link Security, Adv Retry and Report Queue (AUD-131..AUD-137 rework)
| Symbol | Purpose |
| --- | --- |
| `s_link_ch` | Bond channel latched at `BLE_GAP_EVT_CONNECTED`. `AUTH_STATUS`, `SEC_INFO`, and link-ready use this channel, so a `SET_CH`/`UNPAIR` during a link cannot write the old host LTK into the new slot. |
| `s_link_encrypted` | Set from `CONN_SEC_UPDATE` only when `sec_mode.sm == 1` and `sec_mode.lv >= 2`. |
| `link_bond_active()` | `connected && encrypted && bonded && !s_link_drop`. Gates `save_active_sys_attr`, `try_restore_sys_attr` (restore only when a slot has attrs), and `maybe_emit_link_ready`. |
| `s_link_drop` | Set by `UNPAIR` and `SET_CH` while connected; disconnects and drops all security events until the next connect. |
| `s_link_deadline`, `s_link_deadline_armed` | Link must reach encryption before `policy_link_timeout_ticks(slot_valid)` (`10 s` valid slot, `30 s` empty). Missing encryption by the deadline disconnects. Disarmed when encrypted. |
| `SEC_PARAMS_REQUEST` | If `!policy_pairing_allowed(slot_valid, s_link_encrypted && s_peer_bonded)`, replies `BLE_GAP_SEC_STATUS_PAIRING_NOT_SUPP` (`0x85`). Consequence: a valid slot cannot be re-paired by a different host until the user presses Unpair (`UART_MSG_UNPAIR`, `0x04`) on that channel. A host that forgot the keyboard must be told to re-pair only after Unpair. The slot is not overwritten by an unauthenticated pairing attempt. Whitelisting is not implemented. The encryption deadline is `10 s` (valid slot) or `30 s` (empty slot), not the `few seconds` in the audit text; this is a documented deviation. |
| `SYS_ATTR_MISSING` | Replies with `(0, 0)` when no restore is applied. |
| `s_adv_retry`, `s_adv_retry_armed`, `s_adv_retry_at` | `start_adv` failure arms a `1 s` retry via `power_off_schedule_wake(POLICY_ADV_RETRY_TICKS)`. Serviced from `service_timers()`. |
| `restart_adv_if_idle()` | Called from the `KEYBOARD`, `CONSUMER`, and `SYSTEM` command paths. Restarts advertising when `policy_adv_restart_needed()` holds (disconnected, not sleeping, advertising off). |
| `s_hold` | `report_hold_t` (`report_fifo.h`): keyboard FIFO `s_hold.kbd`, Consumer slot `s_hold.cons`, System slot `s_hold.sys` (see below). |
| `flush_pending_reports()` | Calls `report_hold_flush` with `report_link_ready()` and `report_hold_allowed()`. Sends through `send_held_report` (`send_hvx_report` false stops and retries on the next event). |
| `report_link_ready()` | `policy_report_send_ready`: connected, encrypted, bonded, keyboard or boot CCCD enabled, not `s_link_drop`. |
| `report_hold_allowed()` | `policy_report_hold_allowed`: active slot valid, no pairing window, not sleeping. |
| `service_hold_expiry()` | While held and not ready, schedules one wake at the oldest entry's `+3000 ms` deadline through `power_off_schedule_wake`. No busy loop. |

### Report FIFO (`report_fifo.c` / `report_fifo.h`)
- `REPORT_FIFO_CAP` `64U` slots of `REPORT_FIFO_REPORT_LEN` `8U` bytes plus a `uint32_t` arrival tick per slot (`report_fifo_t`, about `768 B`). 64 slots hold 24 press/release pairs inside the 3 s window (`AUD-147`).
- `report_fifo_push(f, rep, now)` appends in order. When full it overwrites the newest slot (and its tick) and returns `false`, so the final key state is delivered and order is never reversed. Intermediate states are coalesced. Keyboard reports are absolute states, so no key can be invented or stuck by an overflow.
- `report_fifo_front` / `report_fifo_pop` give oldest-first delivery. Popped and cleared slots are zeroed. `report_fifo_drop_expired(f, now)` drops expired entries from the head but never the newest one, so the newest keyboard state, including all-released, is always sent on link-up.
- Consumer and System are single slots (`report_slot_t`, 2 B plus arrival tick). An expired slot is dropped (the host never received a held press).
- `report_hold_flush` with `ready == false`: entries are held while `allowed`; otherwise the whole store is cleared. With `ready == true`: keyboard entries are sent in order, then the Consumer and System slots.
- `report_hold_clear` is called on: channel change (`UART_MSG_SET_CH`, different channel), unpair (`UART_MSG_UNPAIR`), pairing start (`open_pair_window`), sleep (`ble_hid_prepare_sleep`), and disconnect when the drop was requested by `s_link_drop`. `BLE_GAP_EVT_CONNECTED` does not clear, so a bonded reconnect within `3000 ms` receives the held reports.
- Host proof: `test_report_fifo_order_and_overflow` and `test_aud147_held_reports` (`tests/test_nrf51_proto.c`): hold then send, `3000 ms` boundary (`3071` held, `3072` expired), release after expiry, overflow, send failure, unencrypted and unbonded link, window, sleep, channel and unpair clears (`report_hold_clear`), tick wrap, and consumer/system expiry.
- Not host-linked: `ble_hid.c` event wiring (clear calls and the expiry wake) is build-verified only; `UNVERIFIED` on hardware.

| Symbol | Parameters & Return | Behavior |
| --- | --- | --- |
| `REPORT_HOLD_CONS_LEN` | `2U` | Consumer and System payload length. |
| `REPORT_HOLD_KIND_KBD`, `REPORT_HOLD_KIND_CONS`, `REPORT_HOLD_KIND_SYS` | `0U`, `1U`, `2U` | Kind passed to `report_send_fn` by `report_hold_flush`. |
| `report_fifo_clear` | `(f) -> void` | Zeroes slots, arrival ticks, head and length. |
| `report_fifo_len` | `(f) -> uint8_t` | Keyboard FIFO occupancy. |
| `report_fifo_front_at` | `(f) -> uint32_t` | Arrival tick of the oldest entry (`0` when empty). |
| `report_hold_pending` | `(h) -> bool` | True when any keyboard entry or Consumer/System slot is held. |
| `report_hold_set_slot` | `(slot, data[2], now) -> void` | Stores a Consumer or System state with its arrival tick (overwrites the previous state). |
| `report_hold_oldest` | `(h, now, *at) -> bool` | Arrival tick of the oldest held item (largest wrap-safe age). |

## Hardware Registers & Notes
- LFCLK uses `NRF_CLOCK_LF_SRC_RC` only (`rc_ctiv=16`, `rc_temp_ctiv=2`); `XTAL` and `SYNTH` are never enabled.
- `FD 02 <ch> FF` is emitted immediately once encrypted/restored or newly written Keyboard Input CCCD notifications are enabled, followed by `FD 01 01/02 FF` Caps state sync.
- SoftDevice fault callback resets via `NVIC_SystemReset()`.

## AUD-143 pairing window (PAIR `0x11`)

- `open_pair_window`: saves the active sys_attr, sets the window salt (`policy_pair_window_salt`), arms a 60 s wake, drops any link and advertises fast under the window address. A second PAIR restarts the window.
- `end_pair_window`: closes the window (expiry, channel change, UNPR, sleep path clears the flag); drops an unbonded link and restores the slot address.
- While open: SEC_PARAMS allows pairing, SEC_INFO does not match the old bond, `save_active_sys_attr` writes nothing. AUTH success stores the slot with `reserved[0]` = window salt, closes the window, then saves sys_attr. A window link that closes before bonding stores nothing.

## Optional RF24 Transport Switch (`ENABLE_RF24=1`, `RECEIVER = logitech | old`)

- `ble_hid_is_rf24_active(void) -> bool`: returns `false` when `ENABLE_RF24=0` (default); returns `true` while SoftDevice is disabled and `rf24_core` owns `NRF_RADIO` under `ENABLE_RF24=1` with build-time selected backend (`config.mk`).
- Sleep & Power-Loss Persistence (`AUD-169`, `AUD-175`, `AUD-176`): `NRF_POWER->GPREGRET` (`rf24_boot_mode_encode`/`decode`: `0xA4` vs `0x00`, no receiver-type bit) retains 2.4G mode across `NRF_POWER->SYSTEMOFF` and soft resets without touching `UICR`, while `mode_rf24` in `0x3D000..0x3DFFF` RF24 NV (`rf24_core_set_saved_mode`, `nrf51_hal_nv_boot_rf24()`, written only on mode changes) preserves 2.4G vs BLE mode across power loss (defaulting to BLE when empty). `s_force_ble_boot` + `rf24_boot_should_enter()` ensure `exit_rf24_to_ble()` stays in BLE for the current session even if saving `mode_rf24 = 0` fails. On 2.4G cold/System OFF boot, `ble_hid_init()` starts RC LFCLK (`nrf51_hal_start_lfclk_rc()`, single boot calibration, never XTAL) and `NRF_RTC1` before `init_rf24_session(false)` (reconnects if bonded, stays idle if unbonded; never auto-pairs), emits `FD 03 03 FF` early, and falls back to BLE (reporting BLE channel) if RF24 init fails.
- Keyboard pairing config (`AUD-163`, `logitech` build): `build_rf24_pair_cfg()` delegates to `rf24_init_kbd_pair_cfg()`, declaring keyboard report support (`report_types = 1E 40 00 00`, `caps = 0x0D` with encryption bit 0 mandatory, `nonzero_tag = 0x1A`, `usability = 0x04`).
- Entering RF24 (`UART_MSG_RF_24G`, `FD 05 ... FF`, argument ignored): drains active BLE/bond_store work, disables `SWI2_IRQn`, calls `sd_softdevice_disable()`, calls `restore_app_irq_priorities()` (`UART0=1`, `GPIOTE/RTC1/SWI2=3`), enables `UART0`/`GPIOTE`/`RTC1`, writes `GPREGRET` + saves `mode_rf24 = 1`, emits `FD 03 03 FF` before `init_rf24_session(true)` / `rf24_runner_on_enter(..., true)` (reconnects if bonded, auto-pairs `30 s` if unbonded in `logitech`), or sets `s_force_ble_boot` and falls back to BLE + reports BLE channel on init failure. Pressing `2.4G` while already active and pairing cancels pairing cleanly.
- Queue, retries, reconnect, keep-alive & LED (`AUD-164`, `AUD-165`, `AUD-171`, `AUD-173`, `AUD-174`, `AUD-178`, `AUD-179`, `AUD-182`, `AUD-183`, `AUD-184`, `AUD-185`, `AUD-186`): `handle_rf24_cmd` pushes reports into `rf24_runner`, which retries transient `NO_ACK`/`RADIO_IO`/`STORAGE` failures at `15 ms` for at most `3 s` from the first undelivered report (`q_len = 0` afterward, holding only a deferred newest state for post-reconnect delivery and replacing held key-downs older than `3 s` or past `60 s` stop with `all-keys-up`), immediately drops lasting errors (`NOT_PAIRED`/`UNCONFIRMED`/`COUNTER_EXHAUSTED`) with no retry, backs off missing-receiver reconnects (any non-lasting reconnect error) up to `5 s` and stops after `1 min` until the next key press, sends one media release (usage `0`) after the link returns if a delivered media press lost its release, treats a `MALFORMED` ACK as delivered, keeps the keep-alive going during typing (reports only pull it earlier), delays the full reconnect until `2 s` of continuous loss, hunts all `24` data channels in one `~22 ms` pass, forwards the receiver's Caps LED report with `uart_proto_send_caps` (`rf24_poll_forward_caps`; `caps off` is sent on 2.4G entry and on return to BLE because the STM32 `ble_bridge` keeps the last `caps_on` until a new flag arrives, and `QUERY_MODE` repeats the last forwarded value), shows the connected LED only after a user switch into 2.4G or pairing, runs `100 / 250 / 1100 ms` keep-alives, and drives 2.4G LED patterns (`rf24_runner_led_step()` inside `ble_hid_tick_led()` -> `power_off_schedule_wake()` while sleeping between changes).
- Exiting RF24 to BLE (`UART_MSG_SET_CH` with `ch < BOND_SLOTS`): cancels pairing, sends `all-keys-up` (`rf24_runner_on_exit`), powers off `NRF_RADIO` + `NRF_TIMER2` + stops `HFCLK`, clears `GPREGRET` + saves `mode_rf24 = 0`, clears `NRF_CLOCK` CT state, calls `restore_app_irq_priorities()`, re-enables SoftDevice + BLE via `ble_hid_init()` (adopting running RC LFCLK), switches BLE slot if needed, and reports mode. `UART_MSG_PAIR` (`0x11`) opens/restarts `30 s` pairing; `UART_MSG_UNPAIR` (`0x04`) cancels pairing, sends `all-keys-up`, erases all `0x3D000..0x3DFFF` bond pages, and goes idle without auto-pairing or touching BLE bonds (`0x3C000..0x3CFFF`).
- Sleep from RF24 (`ble_hid_prepare_sleep`): cancels pairing, calls `rf24_runner_on_sleep()` (sends `all-keys-up`, clears queue, stops keep-alives & LED), powers off `NRF_RADIO` + `NRF_TIMER2` + stops `HFCLK`, keeps `s_rf24_active = true` and `GPREGRET` active, and enters `nrf51_hal_system_off()`. If sleep aborts (`WK_PIN` high), `ble_hid_resume_from_abort()` re-initializes `rf24_core` and calls `rf24_runner_on_wake()`.

## Custom device name

- `format_channel_name` (static) builds `<name>-1`, `-2` or `-3` from `bond_store_get_name()`, or from `BOARD_NAME` when no name is stored. `CH_NAME_MAX` is 18 bytes: 16 for the name, 2 for the suffix. With `ADV_HDR_LEN` (13) this fills the 31-byte advertising packet exactly; `_Static_assert` checks both limits.
- `apply_gap_name` (static) sets the GAP device name and the advertising data. `apply_gap_identity` sets the address and then calls it.
- `handle_name_cmd` (static) handles `UART_MSG_BLE_NAME` in BLE and 2.4 GHz mode. A set stores the name, then applies it at once (BLE) or writes it to flash with `bond_store_commit_offline()` (2.4 GHz). Every request is answered with the stored name.
- The link, the address and the bonds do not change, so a rename never needs a new pairing. A host may show its cached name until it reads the name again.
- The name shown to a Logitech receiver stays `BOARD_NAME`.
- Idle mode: `UART_MSG_IDLE_MODE` calls `apply_idle_conn_params(relaxed)`. Relaxed sends `sd_ble_gap_conn_param_update` with `POLICY_PPCP_RELAXED_*` (interval `24..48` units, latency `30`, timeout `600`); restore passes `0` (PPCP defaults). `s_idle_relaxed` changes only when the SoftDevice returns `NRF_SUCCESS` (or when there is no live link), so a `NRF_ERROR_BUSY` restore is retried on the next key report. Keyboard, Consumer and System reports restore the fast parameters when `s_idle_relaxed` is set. Connect, disconnect and `enter_rf24_mode` reset the flag.
