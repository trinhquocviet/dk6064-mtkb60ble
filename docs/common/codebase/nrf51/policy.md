# `firmware/common/nrf51/src/policy.c` & `policy.h`

## Purpose
Pure, hardware-free decision helpers for the nRF51 firmware: 24-bit `RTC1` tick arithmetic, advertising restart gate, pairing gate, link-timeout selection, UART idle-suspend gate, and the single-slot wake scheduler. Keeping these in one module lets `tests/test_nrf51_proto.c` exercise the same logic that `ble_hid.c`, `power_off.c`, and `uart_proto.c` call on target. Compiled into both the target image and the host test binary (`HOST_SRCS` in `firmware/mtkb60ble/nrf51/Makefile`).

## Constants
| Symbol | Value | Meaning |
| --- | --- | --- |
| `POLICY_TICK_MASK` | `0x00FFFFFFUL` | `RTC1` counter width (24-bit) |
| `POLICY_TICK_HALF` | `0x00800000UL` | Half range for wraparound-safe "deadline reached" |
| `POLICY_TICK_HZ` | `1024UL` | `RTC1` rate (`PRESCALER = 31`) |
| `POLICY_LINK_TIMEOUT_VALID_TICKS` | `10 * 1024` | Link must reach encryption within `10 s` when a bond slot is valid |
| `POLICY_LINK_TIMEOUT_EMPTY_TICKS` | `30 * 1024` | Empty slot (pairing expected) gets `30 s` |
| `POLICY_ADV_RETRY_TICKS` | `1024` | `1 s` retry after a failed `sd_ble_gap_adv_start` |
| `POLICY_UART_IDLE_TICKS` | `22UL` | Idle time before the UART may suspend (AUD-149). `21.5 ms` nominal at `1024 Hz`; minimum real elapsed `(22-1)/1024 s = 20.5 ms`. |
| `POLICY_UART_WAKE_IDLE_MS` | `10UL` | Mirror of STM32 `UART_BLE_WAKE_IDLE_MS` (must match; checked in `test_nrf51_proto`). |
| `POLICY_UART_WAKE_MARGIN_MS` | `10UL` | Required gap between the nRF51 minimum tail and the STM32 wake threshold. |
| `POLICY_REPORT_HOLD_TICKS` | `3072UL` | `3000 ms` hold for reconnect reports (AUD-147). |
| `POLICY_PPCP_MIN_CONN_INT`, `POLICY_PPCP_MAX_CONN_INT`, `POLICY_PPCP_SLAVE_LATENCY`, `POLICY_PPCP_CONN_SUP_TIMEOUT` | `6U`, `12U`, `20U`, `400U` | Preferred connection parameters (AUD-148). |
| `POLICY_PPCP_RELAXED_MIN_CONN_INT`, `POLICY_PPCP_RELAXED_MAX_CONN_INT`, `POLICY_PPCP_RELAXED_SLAVE_LATENCY`, `POLICY_PPCP_RELAXED_CONN_SUP_TIMEOUT` | `24U`, `48U`, `30U`, `600U` | Relaxed connected-idle parameters (`30-60 ms`, latency `30`, timeout `6.0 s`) requested in T1b while keeping the link connected. |
| `POLICY_WAKE_MIN_TICKS` | `2UL` | Minimum scheduling distance (nRF51 RTC compare errata) |
| `wake_sched_t` | `struct { bool armed; uint32_t at; }` | Single pending `RTC1` `CC[0]` deadline |

## Public Functions
| Function | Parameters & Return | Behavior |
| --- | --- | --- |
| `policy_ticks_since` | `(now, then) -> uint32_t` | `(now - then) & MASK`; elapsed ticks with wrap. |
| `policy_ticks_until` | `(now, deadline) -> uint32_t` | `(deadline - now) & MASK`. |
| `policy_deadline_reached` | `(now, deadline) -> bool` | True when `since(now, deadline) < HALF`. Handles 24-bit wrap. |
| `policy_adv_restart_needed` | `(connected, sleeping, adv_off) -> bool` | True only when disconnected, not sleeping, and advertising is off. Used by the `KEYBOARD`/`CONSUMER`/`SYSTEM` restart path in `ble_hid.c`. |
| `policy_pairing_allowed` | `(slot_valid, encrypted_with_bond) -> bool` | True when the slot is empty, or the link is encrypted with the stored bond. Otherwise `SEC_PARAMS_REQUEST` is answered with `BLE_GAP_SEC_STATUS_PAIRING_NOT_SUPP`. |
| `policy_link_timeout_ticks` | `(slot_valid) -> uint32_t` | `10 s` or `30 s` link-encryption deadline. |
| `policy_uart_idle_due` | `(now, last_activity) -> bool` | True when `since(now, last_activity) >= POLICY_UART_IDLE_TICKS`. |
| `policy_uart_margin_ok` | `(tail_ticks, wake_idle_ms) -> bool` | True when `(tail_ticks - 1) * 1000 >= (wake_idle_ms + POLICY_UART_WAKE_MARGIN_MS) * POLICY_TICK_HZ` (exact minimum real tail versus STM32 threshold). |
| `policy_report_expired` | `(now, at) -> bool` | True when `since(now, at) >= POLICY_REPORT_HOLD_TICKS`. |
| `policy_report_hold_allowed` | `(slot_valid, window_open, sleeping) -> bool` | True only for a bonded slot with no pairing window and not sleeping. |
| `policy_report_send_ready` | `(connected, encrypted, bonded, cccd, link_drop) -> bool` | True only when all are true and `link_drop` is false. |
| `policy_conn_params_valid` | `(min_int, max_int, latency, timeout) -> bool` | Range checks plus `timeout x 4 > (latency + 1) x max_int`. |
| `wake_sched_request` | `(s, now, ticks_ahead, *arm_at) -> bool` | Clamps distance to `>= 2`, computes `at = now + d`. Replaces the pending deadline only when the candidate is strictly earlier. Returns `true` and writes `*arm_at` when the hardware compare must be (re)armed. |
| `wake_sched_fired` | `(s) -> void` | Marks the deadline consumed (called from `RTC1_IRQHandler`). |
| `wake_sched_cancel` | `(s) -> void` | Clears the pending deadline. |

## Callers
- `power_off.c`: `wake_sched_request`, `wake_sched_fired`, `wake_sched_cancel` on a single static `s_wake`.
- `uart_proto.c`: `policy_uart_idle_due` in `uart_proto_service_idle`.
- `ble_hid.c`: `policy_pairing_allowed`, `policy_link_timeout_ticks`, `policy_adv_restart_needed`, `POLICY_ADV_RETRY_TICKS`, `policy_deadline_reached`, `policy_report_*`, `POLICY_REPORT_HOLD_TICKS`, `POLICY_PPCP_*`, `policy_conn_params_valid`.
- `report_fifo.c`: `policy_report_expired`, `policy_ticks_since`.

## Verification
- `tests/test_nrf51_proto.c`: `test_policy_helpers` (wrap, deadline, pairing gate, timeout selection, UART tail and margin boundary at `21`/`22` ticks, PPCP validity at timeout `63`/`64`) and `test_wake_scheduler_earliest_deadline` (earliest-deadline retention, minimum distance, 24-bit wrap).
- Host-only proof. Target timing (`RTC1` compare behaviour under SoftDevice) is `UNVERIFIED` on hardware.

## AUD-143 pairing-window helpers

| Symbol | Signature / value | Purpose |
| --- | --- | --- |
| `POLICY_PAIR_WINDOW_TICKS` | `60UL * POLICY_TICK_HZ` | 60 s pairing window on the RTC tick. |
| `policy_pair_window_salt` | `(uint8_t slot_salt) -> uint8_t` | Window salt = slot salt + 1; `0xFF` wraps to `1` so the window never uses salt 0 (today's address). |
| `policy_pair_window_open` | `(bool armed, uint32_t now, uint32_t deadline) -> bool` | Open while armed and before the 24-bit deadline (wrap-safe). |
| `policy_pairing_window_allowed` | `(bool window_open, bool slot_valid, bool encrypted_with_bond) -> bool` | Window open allows pairing; closed falls back to `policy_pairing_allowed`. |
