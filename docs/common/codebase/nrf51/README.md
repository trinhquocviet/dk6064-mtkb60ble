# `firmware/common/nrf51/` — Shared `nRF51822-QFAA` `S130 v2.0.1` BLE HID Firmware

Bare-metal C11 BLE radio firmware shared by every board that uses the `nRF51822-QFAA` with `S130 v2.0.1`. It keeps the flashed MBR (`0x00000`) and SoftDevice (`0x01000..0x1AFFF`) and runs a 4 KB loader at `0x0001B000` and the custom application from `0x0001C000`.

Each board supplies its own `board_nrf51.h` (pins and names) through its `-Isrc` include path. The shared constants live in `nrf51_common.h`. Board values and the list a new board must define: [mtkb60ble board.md](../../../mtkb60ble/codebase/nrf51/board.md).

## Layout

| Path | Owner |
| --- | --- |
| `firmware/common/nrf51/src/*.{c,h}` | Shared (this folder's docs) |
| `firmware/common/nrf51/ld/nrf51822_s130_v2.ld` | Shared, same chip, same S130 RAM base |
| `firmware/<board>/nrf51/src/board_nrf51.h` | Board (pins, names) |
| `firmware/<board>/nrf51/Makefile`, `config.mk`, `tests/` | Board build unit |

## Module Registry

| Module | Source | Documentation |
| --- | --- | --- |
| Shared constants | `src/nrf51_common.h` | [common.md](./common.md) |
| Linker Script | `ld/nrf51822_s130_v2.ld` | [linker.md](./linker.md) |
| Startup & Vectors | `src/startup_nrf51822.c` | [startup.md](./startup.md) |
| UART0 & `0xFD..0xFF` Codec, idle suspend | `src/uart_proto.{h,c}` | [uart_proto.md](./uart_proto.md) |
| 3-Slot Bond & Channel Store | `src/bond_store.{h,c}` | [bond_store.md](./bond_store.md) |
| S130 BLE HID + Security + Report FIFO | `src/ble_hid.{h,c}`, `src/report_fifo.{h,c}` | [ble_hid.md](./ble_hid.md) |
| `WK_PIN` Debounce, RTC1 wake scheduler & System OFF | `src/power_off.{h,c}` | [power_off.md](./power_off.md) |
| Pure Policy Helpers | `src/policy.{h,c}` | [policy.md](./policy.md) |
| Application Entry & Loop | `src/main.c` | [main.md](./main.md) |
| Image format, version report, entry into the loader | `src/radio_image.h`, `src/radio_update.{h,c}` | [radio_update.md](./radio_update.md) |
| Radio loader (update over USB) | `loader/*`, `ld/nrf51822_loader.ld` | [loader.md](./loader.md) |

## Build Rules

- Object link order is fixed in each board Makefile (`APP_SRCS`): `ble_hid, bond_store, main, policy, power_off, radio_update, report_fifo, uart_proto`, after `startup_nrf51822`. Link-time optimisation makes the image depend on this order; keep it.
- The linker script is shared. `ram-base-check` compares `ORIGIN(RAM)` in it with `APP_RAM_BASE_ADDR` in `nrf51_common.h`.
- Zero-comment check covers `firmware/common/nrf51/` as well as the board unit (`test` target).
- `radio.mk` also builds the loader and packs two files with `scripts/radio_image.py`: `build/nrf51_full.hex` (loader + app + confirmed record, for the first SWD flash) and `build/nrf51_radio.upd` (header + app, for `kbdctl.py radio-flash`).

## Power-Down Sequence (Zero-Leak System OFF)

1. STM32 drives `PA15` (`P0.00 WK_PIN`) push-pull LOW; `GPIOTE PORT` event wakes CPU (`SENSE = LOW`, `NOPULL` -> `0 µA` pull-up leak).
2. `power_off_should_sleep()` confirms `P0.00 == 0` continuously for `>= 21` `RTC1` ticks (`~20 ms` at `1024 Hz`) and waits until `uart_proto_is_idle()` and `!bond_store_is_busy()`.
3. `ble_hid_prepare_sleep()` stops advertising, saves `sys_attr`, disconnects any active BLE link cleanly, and flushes pending NV flash commits.
4. `power_off_commit_system_off()` turns `P0.01` (`LCTRL`) OFF, calls `uart_proto_deinit()` (`UART0->ENABLE = 0`, `P0.09`/`P0.11` disconnected input `0x00000002`), stops `RTC1`, arms `P0.00` as `0x00020004` (`PULLDOWN | SENSE_HIGH`), re-checks `P0.00 == 0` against late wake races, and calls `sd_power_system_off()` (`SVC 0x3C`).

With `BOARD_WK_PULSE=1` (DK6064) steps 1 and 2 are replaced by a `FD 12 5A A5 FF` sleep frame plus the pulse latch, see [dk6064 `wk_pulse.md`](../../../dk6064/codebase/nrf51/wk_pulse.md). `PIN_LED` (`P0.01`) exists only with `BOARD_NRF_LED 1`; the `WK_PIN`/UART pins come from the board header. A board without an LED on `P0.01` must keep that pin disconnected.

## Host Tests

- Shared standalone suite (`make -C firmware/common/nrf51 clean all test`): runs `zero-comment-check`, `ram-base-check`, `arm-check` (`ENABLE_RF24=0` and `ENABLE_RF24=1`), and ASan/UBSan host tests (`test_common_nrf51_ble`, `test_common_nrf51_rf24`, `test_common_nrf51_old`) using SoftDevice S130 stubs in `tests/stubs/` to verify `ble_hid.c` (all 13 GATT characteristics and HID-over-GATT security modes, SoftDevice error reset, connection isolation, failed `SEC_INFO_REQUEST`, `sys_attr` save/restore, advertising restart/retry/sleep-cancel, pending identity reconfigure, link timeout, `PAIR`/`UNPAIR` link-drop gating, `FD 02` link-ready gate, report hold allowed/refused, sleep/abort, RF24 mode switch/boot/fallback) plus `uart_proto` idle suspend, `bond_store` slot/sys_attr bounds, `power_off` debounce/wake scheduling, `policy`, and `report_fifo`.
- Board unit suites (`tests/test_nrf51_proto.c`, `tests/test_pulse.c`, `tests/test_sleep_frame.c`) run under `-fsanitize=address,undefined` against board-specific `board_nrf51.h`.
