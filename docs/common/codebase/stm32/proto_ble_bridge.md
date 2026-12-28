# `firmware/common/stm32/src/protocol/ble_bridge.c` & `ble_bridge.h`

## Purpose
Implements the `STM32 <-> nRF51822-QFAA` binary `USART1` frame codec (`0xFD .. 0xFF`), defense-in-depth command allowlist (unconditionally rejecting `0x0E` radio DFU), strict framed `FD <flag> <val> FF` Caps/channel/mode RX parser with mid-frame `0xFD` resync, and a `128 B` (`32 × 4 B`) `BLE_RECONNECTING` FIFO that buffers post-Deep-Sleep keystrokes and preserves key releases under overflow or timeout.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `BLE_BRIDGE_FIFO_CAP` | `32U` | Maximum buffered reconnect events (`128 B` static RAM, 16 full keystrokes) |
| `BLE_RECONNECT_T_RECONNECT_MS`, `BLE_RECONNECT_TIMEOUT_MS`, `BLE_RECONNECT_PACE_MS` | `1200UL`, `3000UL`, `12UL` | Configured `t_reconnect` window passed by `main.c` `ops_on_ble_reconnect_start` (replay on nRF link hint OR `t_reconnect`, placeholder until Phase 1 Step 1.2b measurement), hard `3000 ms` all-keys-up ceiling, and `12 ms` per-keyboard-frame replay spacing (`>= 7.5 ms` BLE connection interval) |
| `ble_bridge_ev_type_t` (`BLE_EV_KEY_DOWN`, `BLE_EV_KEY_UP`, `BLE_EV_MODS`, `BLE_EV_CONS`, `BLE_EV_SYS`) | `enum` | Compact event tags (`1..5`) stored in reconnect queue entries |
| `ble_bridge_ev_t` | Packed `4 B` `struct` | `{ uint8_t type; uint8_t mods; uint16_t code; }` (`_Static_assert == 4 B`) |
| `ble_bridge_state_t` | `struct` | `q[32]` (`_Static_assert == 128 B`), `wait_link_only`, `last_replay_ms` / `have_replay_ts`, `shadow_*` / `replay_*` (including `replay_cons` / `replay_sys`), RX parser state, Caps/channel status, and diagnostic counters |
| `ble_rx_event_t` | `struct` | Decoded `caps_changed`, `caps_on`, `ble_status_hint`, `rf24_ack`, `ble_channel` output from `ble_bridge_poll_rx()` |
| `BLE_BRIDGE_NAME_MAX`, `BLE_BRIDGE_NAME_OP_READ`, `BLE_BRIDGE_NAME_OP_SET`, `BLE_BRIDGE_RX_FRAME_MAX` | `16U`, `0x00U`, `0x01U`, `19` | BLE name length, name request operations, longest frame from the radio |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `ble_bridge_init` | `(ble_bridge_state_t *st) -> void` | Resets `s_tx_frames` and clears queue, shadows, RX state, and counters. |
| `ble_bridge_send_keyboard` | `(uint8_t mods, const uint8_t keys[6]) -> bool` | Sanitizes payload bytes (`mods & 0x7F` if `>= 0xFD`, key slots `0x00..0xA4` incl. `0x01..0x03` ErrorRollOver/POSTFail/ErrorUndefined) so `0xFD/0xFE/0xFF` never appear in payload `1..9`, transmits 11 B `FD 00 <mods> 00 <k0..k5> FF` 6KRO frame, and increments `s_tx_frames` on UART write success. |
| `ble_bridge_send_consumer`, `ble_bridge_send_system` | `(uint16_t usage) -> bool` | Validates `usage <= 0x02FF` (Consumer) / `<= 0x00B7` (System) with payload bytes `< 0xFD`, then transmits 5 B `FD 0B <lo> <hi> FF` or `FD 0C <lo> <hi> FF`. |
| `ble_bridge_send_battery` | `(uint8_t pct) -> bool` | Clamps `pct <= 100` and sends 5 B `FD 0D <pct> 00 FF`. |
| `ble_bridge_send_query` | `void -> bool` | Sends 5 B `FD 10 00 00 FF` (mode/Caps query to the nRF51). |
| `ble_bridge_request_name` | `(ble_bridge_state_t *st, uint8_t op, const uint8_t name[16]) -> bool` | Clears `st->name_known` and sends the 20-byte `FD 13 <op> <name[16]> FF`. The caller has already checked the name bytes (`vial_hid.c`). The radio answers `FD 04 <name[16]> FF`; `ble_bridge_poll_rx` copies it to `st->name` and sets `st->name_known`. |
| `ble_bridge_request_radio` | `(ble_bridge_state_t *st, uint8_t op) -> bool` | Clears `st->radio_info_known` and sends `FD 14 <op> <op ^ 0xA5> FF`. `op`: `BLE_BRIDGE_RADIO_OP_INFO` 0, `BLE_BRIDGE_RADIO_OP_ENTER` 1, `BLE_BRIDGE_RADIO_OP_CONFIRM` 2; key `BLE_BRIDGE_RADIO_OP_KEY`. The reply `FD 05` fills `st->radio_info` (`BLE_BRIDGE_RADIO_INFO_LEN` 5). |
| `ble_bridge_send_idle_mode` | `(bool relaxed) -> bool` | Sends `FD 15 <relaxed> <relaxed ^ 0xA5> FF` (`BLE_BRIDGE_CMD_IDLE_MODE`, `BLE_BRIDGE_IDLE_KEY`) to toggle T1b relaxed BLE connection parameters while staying connected. |
| `ble_bridge_set_muted` | `(bool muted) -> void` | Blocks every frame to the radio during an update; send functions return `false`. |
| `ble_bridge_rx_reset` | `(ble_bridge_state_t *st) -> void` | Drops a half-received frame. |
| `ble_bridge_request_query` | `(ble_bridge_state_t *st) -> void` | Marks a query pending. Called once after `ble_hid` status hint and after a key-driven wake when BLE is the active transport. |
| `ble_bridge_query_pump` | `(st, uint32_t now_ms, bool ble_active) -> bool` | Sends the pending query only while `ble_active` (WK high, BLE active, not USB). Clears pending when BLE is inactive so a query is never sent with WK low. Enforces `BLE_QUERY_MIN_INTERVAL_MS` (`1000 ms`) between sends; a blocked request stays pending. A `FD 03` reply updates only the channel hint and does not confirm the link (only `FD 02` sets `link_confirmed`). |
| `BLE_QUERY_MIN_INTERVAL_MS` | `1000UL` | Minimum spacing between query frames. |
| `ble_bridge_send_cmd` | `(uint8_t cmd) -> bool` | **Hard Allowlist**: accepts ONLY `{0x04, 0x07, 0x08, 0x09, 0x0A}` (`11 B` `FD <cmd> 01×8 FF`); unconditionally drops all other bytes (including `0x0E`) returning `false` with zero UART bytes written. |
| `ble_bridge_send_rf24_mode` | `(void) -> bool` | Sends `FD 05 00 00 00 00 00 00 00 00 FF` (`BLE_BRIDGE_CMD_RF24_MODE 0x05U`) as an explicit function; never routed through `ble_bridge_send_cmd`. Reply `FD 03 03 FF` (`BLE_BRIDGE_MODE_RF24 3U`) sets `rf24_ack`, `rf24_mode`, `link_confirmed` and `ble_status_hint`. |
| `ble_bridge_rf24_mode` / `ble_bridge_set_rf24_mode` | `(st) -> bool` / `(st, bool) -> void` | 2.4G flag. Flag 3 values `0..2` (and `4`) stay BLE channels and clear the flag; value `3` never reaches `ble_channel`. The STM32 reply window (`POWER_SAVE_RF24_REPLY_MS 1500UL`) lives in `kbd_power_save`. |
| `ble_bridge_flush_empty` | `void -> void` | Calls `uart_ble_flush_tx()` first to guarantee TX ring room, sends empty keyboard (`0`), consumer (`0`), and system (`0`) frames, and flushes again. |
| `ble_bridge_tx_frames` | `void -> uint32_t` | Returns cumulative sent TX frame counter for `0xFD 0x01` telemetry. |
| `ble_bridge_reconnect_cancel` | `(ble_bridge_state_t *st) -> void` | Stops `BLE_RECONNECTING`: drops the queue, shadows and replay state without sending anything. Used on timeout and when reports are flushed on leaving BLE (`AUD-193`). |
| `ble_bridge_reconnect_begin` | `(ble_bridge_state_t *st, uint32_t now_ms, uint16_t wait_ms) -> void` | Arms `BLE_RECONNECTING` buffering; `wait_ms == 0` enables `wait_link_only` (hold until `link_ready` or `3000 ms` timeout), while explicit `wait_ms > 0` holds until `link_ready` or `min(wait_ms, 3000 ms)`. Clears shadows, replay state, and pacing timers. |
| `ble_bridge_queue_push_report` | `(st, mods, keys[6], cons, sys) -> void` | Sanitizes inputs (dropping duplicate key bytes so six `0x01` ErrorRollOver slots queue one event), diffs against `shadow_*`, coalesces consecutive non-zero or zero `MODS`/`CONS`/`SYS` transitions, pairs `KEY_DOWN+KEY_UP` / non-zero->zero transitions on overflow, never drops release events (`KEY_UP`, `MODS->0`, `CONS->0`, `SYS->0`), and updates `shadow_*`. |
| `ble_bridge_queue_pump` | `(st, now_ms, link_ready) -> bool` | Holds until `link_ready` (or non-link-only `ready_ms`), forces all-keys-up (`ble_bridge_flush_empty`) on `3000 ms` timeout under continuous pumping if unconfirmed with pending items, paces replayed keyboard frames at `>= BLE_RECONNECT_PACE_MS` (`12 ms`), and calls `converge_shadow_state()` on drain so final keyboard/consumer/system state matches `shadow_*`. |
| `ble_bridge_is_reconnecting`, `ble_bridge_queue_len` | `const ble_bridge_state_t * -> bool` / `uint8_t` | Query reconnect buffering state and queued event count. |
| `ble_bridge_poll_rx` | `(ble_bridge_state_t *st, ble_rx_event_t *ev) -> bool` | Drains `uart_ble_read_byte()`; parses strictly framed `FD <flag> <val> FF` packets (4 B; flag `4`, the BLE name, is 19 B) (resyncing on mid-frame `0xFD`, rejecting unframed 2-byte sequences, validating `flag1 <= 2`, `flag2/3 <= 4`). Flag `1` (`FD 01 <val> FF`): updates `st->caps_on` (`1` = on, `0`/`2` = off). Flag `2` (`FD 02 <ch> FF`): updates `st->ble_channel`, sets `ev->ble_status_hint = true`, and sets `st->link_confirmed = true`. Flag `3` (`FD 03 <rMode> FF`): accepts `rMode <= 4` (`0/1/2` BLE channel, `4` ESB), updates `st->ble_channel` / `ev->ble_channel` only, and leaves `ev->ble_status_hint`, `st->link_confirmed`, and `st->caps_on` untouched. |
| `ble_bridge_caps_on` | `const ble_bridge_state_t * -> bool` | Returns last decoded BLE host Caps Lock state. |
| `ble_bridge_test_reset_stats` | `HOST_TEST` helper | Clears module TX counter for unit tests. |

## Hardware Registers & Notes
- Pure C11 over `hal/uart_ble.h`; zero direct hardware register access (100% host-testable).
- Security invariant: payload bytes `1..len-2` across every frame path are sanitized `< 0xFD` (keyboard keys `0x00..0xA4`), so `0xFD 0x0E` can never appear mid-frame and `ble_bridge_send_cmd()` enforces allowlist `{0x04, 0x07, 0x08, 0x09, 0x0A}` unconditionally.
- Mods sanitizer (`AUD-099`, intentional): `mods >= 0xFD` (7+ modifiers incl. `RGui`) clears bit 7 (drops `RGui`). The byte after mods is a fixed `0x00`, so `FD 0E` cannot form there, but the stock nRF51 UART parser is closed-source and may resync on any mid-frame `0xFD`; keeping every payload byte `< 0xFD` preserves the invariant at the cost of `RGui` fidelity only in the 7+-modifier chord.
