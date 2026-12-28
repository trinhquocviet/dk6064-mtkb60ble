# `firmware/common/nrf51/src/power_off.c` & `power_off.h`

## Purpose
Zero-leak `P0.00` (`WK_PIN`) sleep-edge detection (`GPIOTE PORT` sense on `GPIO->PIN_CNF[0]`, no `GPIOTE IN` channels), a single shared `RTC1` (`1024 Hz`) compare used as the wake scheduler, `LCTRL` LED (`P0.01`) control, and `sd_power_system_off()` (`SVC 0x3C`) entry with a reset fallback. Debounce state machine and wake scheduling are pure host-testable logic under `-DHOST_TEST`.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `POWER_OFF_DEBOUNCE_TICKS` | `21UL` | Minimum continuous `P0.00 == 0` duration (`~20.5 ms` at `1024 Hz`) before sleep |
| `power_off_state_t` | `struct` | `{ low_debouncing, low_start_tick, sleep_attempts, sleep_aborts }` |
| `s_wake` | `wake_sched_t` (static) | Single pending `RTC1` `CC[0]` deadline, owned by `policy.c` helpers (`wake_sched_request` keeps the earliest deadline) |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `power_off_init` | `void -> void` | Cancels scheduler, `P0.01` LED OFF, `P0.00` input `NOPULL` + `SENSE_Low`, clears and enables `GPIOTE PORT` at `APP_IRQ_PRIORITY_LOW`, restarts `RTC1` (`PRESCALER = 31`) at `APP_IRQ_PRIORITY_LOW`. |
| `power_off_ticks` | `void -> uint32_t` | Returns 24-bit `NRF_RTC1->COUNTER` (`0..0x00FFFFFF`). |
| `power_off_set_led` | `(bool on) -> void` | Sets or clears `P0.01` (`LCTRL`). |
| `power_off_schedule_wake` | `(uint32_t ticks_ahead) -> void` | Under `PRIMASK`, calls `wake_sched_request()`. Arms `CC[0]` only when the candidate deadline is strictly earlier than the pending one. Minimum `2` ticks ahead (nRF51 RTC compare errata). |
| `power_off_cancel_wake` | `void -> void` | Under `PRIMASK`, clears scheduler, `COMPARE0` INTENCLR, and the compare event. |
| `power_off_wk_is_high` | `void -> bool` | Samples `(NRF_GPIO->IN >> PIN_WK) & 1`. |
| `power_off_sm_reset`, `power_off_sm_step` | state machine API | Debounce logic. Requires `P0.00 == 0` for `>= 21` ticks plus `uart_idle && !flash_busy`; aborts (`sleep_aborts++`) when `P0.00` rises. Writes the next wake delay to `out_wake_ticks`. |
| `power_off_should_sleep` | `(bool uart_idle, bool flash_busy) -> bool` | Disarms `P0.00` sense during debounce, steps the state machine, schedules the wake deadline while still debouncing or waiting, and returns `true` when ready for System OFF. |
| `power_off_commit_system_off` | `void -> bool` | Re-checks `P0.00`; LED OFF; `uart_proto_deinit()`; cancels wake; `RTC1` stop; `PIN_CNF[0] = 0x00020004` (`PULLDOWN \| SENSE_HIGH`); clears `GPIOTE` event. If `P0.00` is high after arming (late rise race), restores UART and debounce and returns `false`. Otherwise calls `sd_power_system_off()` then `sd_nvic_SystemReset()` as a fallback and returns `true`. |
| `power_off_abort_cleanup` | `void -> void` | Resets debounce and re-arms `P0.00` `NOPULL \| SENSE_LOW`. |
| `GPIOTE_IRQHandler` | `void -> void` | Clears `EVENTS_PORT`. If `P0.00` is low, disarms `SENSE` (debounce owns the line). Calls `uart_proto_on_rx_sense()` (resumes UART on any port event while suspended) and `__SEV` so the superloop runs. |
| `RTC1_IRQHandler` | `void -> void` | Clears `EVENTS_COMPARE[0]`, calls `wake_sched_fired()`, and `__SEV`. |
| `power_off_test_reset`, `power_off_test_set_wk`, `power_off_test_advance_ticks`, `power_off_test_system_off_calls`, `power_off_test_led_state`, `power_off_test_state` | `HOST_TEST` | Reset mock state, drive virtual `P0.00`, advance mock `RTC1`, read `sd_power_system_off` count, LED, debounce state. |
| `power_off_test_wake_armed_at`, `power_off_test_fire_wake` | `HOST_TEST` | Read the armed `CC[0]` deadline (returns `false` when not armed); fire the pending wake as the ISR would. |

## Pulse method (`BOARD_WK_PULSE=1`, DK6064)

Compiled only when the board header defines `BOARD_WK_PULSE 1` (not in the host-test build). `WK_PIN` rests LOW. A HIGH pulse wakes the radio from System OFF and is otherwise only an event. LOW never means sleep. Full protocol, state table and failure cases: [dk6064 `wk_pulse.md`](../../../dk6064/codebase/nrf51/wk_pulse.md).

| Symbol | Type / value | Purpose / Constraints |
| --- | --- | --- |
| `POWER_OFF_FALLBACK_TICKS` | `3600UL * 1024UL` | Radio-side silence limit (1 h) before the fallback soft idle. Must stay below `0x800000` ticks (policy half range) |
| `power_off_pulse_on_cmd` | `(const uart_cmd_t *cmd) -> bool` | Called by `main()` for every command. Refreshes the silence timer, leaves soft idle (`ble_hid_resume_from_abort()`), and for `UART_MSG_SLEEP` sets the sleep request and returns `true` (consumed); any other command cancels a pending request |

Behaviour that differs from the level method:
- `P0.00` is armed `NOPULL | SENSE_High` from `power_off_init()` on. The `GPIOTE PORT` ISR latches `s_pulse` for every port event while a sleep request is pending or the UART is not suspended (so a pulse that already ended before the ISR ran is still seen), and for an event with `P0.00` HIGH while the UART is suspended. `P0.00` LOW is never a sleep condition and the debounce state machine is not used.
- `power_off_should_sleep()` returns `true` only when a sleep request is pending and `uart_proto_is_idle()` and no flash is busy. A pending pulse cancels the request. While no request is pending it checks the silence timer; at `POWER_OFF_FALLBACK_TICKS` it runs `ble_hid_prepare_sleep()` and enters soft idle (System ON, BLE stopped, UART idle suspend and `SENSE` armed, about a few uA, `Inference`) instead of System OFF. A pulse or any valid frame leaves soft idle through `ble_hid_resume_from_abort()`.
- A pulse while awake with no request pending means the STM32 restarted or lost its sleep state: the radio sends all-keys-up (keyboard, consumer, system) so no key stays stuck on the host.
- `power_off_commit_system_off()` aborts when `s_pulse` is set or `P0.00` is HIGH, stops UART and `RTC1`, arms `0x00020000` (`NOPULL | SENSE_High`), re-checks `s_pulse`, the pin and `EVENTS_PORT`, then calls `sd_power_system_off()`. The pulse is `5 ms` against a window of a few microseconds, so a pulse starting in the last window is still HIGH at System OFF entry and wakes the chip at once.
- `power_off_wk_is_high()` returns "radio not in soft idle" (used by `main()` to schedule LED wakes).
- No pull is used in System OFF: with the STM32 in reset `PA15` (JTDI) is pulled up and wakes the radio, which then re-syncs from the next sleep frame or pulse.

## Board LED option

`power_off_init()` and `power_off_set_led()` touch `PIN_LED` only when `BOARD_NRF_LED` is `1`. With `0` the pin is never configured (DK6064: `P0.01` shares the net with `WK_PIN` and must stay disconnected) and `power_off_set_led()` does nothing.

## Hardware Registers & Notes
- Never writes directly to `NRF_POWER->SYSTEMOFF` (`0x40000500`), avoiding the suspected stock `RC-1` S130 MPU HardFault (`Inference`, see `docs/mtkb60ble/battery.md`). Entry is through `sd_power_system_off()` only.
- Never allocates a `GPIOTE->CONFIG[n]` `IN` channel (`~1 mA` HFCLK leak).
- Never leaves the internal pull-up enabled on `P0.00` while awake (`NOPULL`, avoids contention with STM32 `PA15` LOW).
- `sd_power_system_off()` return path and the `sd_nvic_SystemReset()` fallback are not covered by host tests (`UNVERIFIED` on hardware).
- When `ENABLE_RF24=1` and `ble_hid_is_sd_enabled()` is false, `power_off_commit_system_off()` enters System OFF directly via `nrf51_hal_system_off()` without re-enabling SoftDevice.
