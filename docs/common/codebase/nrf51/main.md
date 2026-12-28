# `firmware/common/nrf51/src/main.c`

## Purpose
Application bootstrap and ultra-low-power `sd_app_evt_wait()` event loop coordinating early `UART0` capture, NV bond recovery, `S130 v2.0.1` BLE HID stack, advertising LED timing, and `WK_PIN` System OFF transitions.

## Data Structures & Constants
None (stateless loop).

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `main` | `void -> int` | Calls `uart_proto_init()` first (immediately capturing STM32's `20 ms` post-wake UART window), then `bond_store_init()`, `ble_hid_init()`, and `power_off_init()`. Loops draining BLE/SoC events (`ble_hid_poll_events()`), UART RX frames (`uart_proto_pop_cmd()` -> `ble_hid_handle_cmd()`), NV flash state (`bond_store_poll()`), a requested restart into the loader (`radio_update_poll()`), stale partial-frame expiration (`uart_proto_expire_stale(power_off_ticks())`), and idle UART suspend (`uart_proto_service_idle(power_off_ticks())`). With `BOARD_WK_PULSE=1` every popped command first goes through `power_off_pulse_on_cmd()` (sleep frame, silence timer). Enters System OFF via `ble_hid_prepare_sleep()` + `power_off_commit_system_off()` (aborting cleanly via `ble_hid_resume_from_abort()` and immediately rescheduling `ble_hid_tick_led()` wake if `PA15` rises mid-teardown), otherwise schedules LED blink wake and sleeps via `sd_app_evt_wait()`. |

## Hardware Registers & Notes
- Early `uart_proto_init()` prior to `sd_softdevice_enable()` ensures `UART0` RX is ready within microseconds of waking from System OFF before STM32 sends its first `0xFD` command.
- When compiled with `ENABLE_RF24=1`, `main()` gates `bond_store_poll()` and `bond_store_is_busy()` (passed to `power_off_should_sleep()`) on `ble_hid_is_sd_enabled()`, and falls back from `sd_app_evt_wait()` to `__WFE()` while SoftDevice is disabled for 2.4 GHz RF24 mode.
