# `firmware/dk6064/nrf51/` (`Makefile`, `config.mk`, `src/board_nrf51.h`)

## Purpose
DK6064 radio unit: the shared BLE firmware in `firmware/common/nrf51/` built for the `MDBT40-P` (`nRF51822`) on DK6064 with the pulse `WK_PIN` method. BLE with 3 hosts plus the shared 2.4G code (`firmware/common/rf24/`). Pin facts: [hardware.md](../../hardware.md). `S130 v2.0.1`, the bond store location (`0x3C000`, 4 pages) and the linker script are the same as on MTKB60BLE.

## Data Structures & Constants
| Symbol | Value | Purpose / Constraints |
| --- | --- | --- |
| `PIN_WK` | `0U` (`P0.00`) | Wake input from STM32 `PA15`: input, no pull, `SENSE` high. `P0.01` is on the same net and is never configured |
| `PIN_UART_TX` | `11U` (`P0.11`) | `UART0` TXD to STM32 `PA10` (swapped against MTKB60BLE) |
| `PIN_UART_RX` | `9U` (`P0.09`) | `UART0` RXD from STM32 `PA9` |
| `BOARD_NRF_LED` | `0` | No radio LED: `PIN_LED` is not defined, so any use fails to compile and `power_off.c` never configures `P0.01` |
| `BOARD_WK_PULSE` | `1` | Pulse method and `0x12` sleep frame (see [wk_pulse.md](./wk_pulse.md)) |
| `BOARD_NAME`, `BOARD_MFG_NAME` | `"DK6064"` | BLE base name (channel names `DK6064-1..3`) and DIS manufacturer |
| `BOARD_NAME_LEN` | `sizeof(BOARD_NAME) - 1U` (`6`) | Default name length without the channel suffix |
| `BOARD_ID` | `2U` | Board number in the radio image header (`1` MTKB60BLE, `2` DK6064). The loader and `kbdctl.py` refuse an image for another board |
| `BOARD_RADIO_VERSION_MAJOR`, `BOARD_RADIO_VERSION_MINOR`, `BOARD_RADIO_VERSION_PATCH` | `2, 1, 0` | Radio version, the same as the STM32 version of the release; read by `scripts/radio_image.py` |

## Build
- `make -C firmware/dk6064/nrf51 clean all` writes `build/nrf51_ble.{elf,bin,map}`, `build/nrf51_full.hex` (first SWD flash) and `build/nrf51_radio.upd` (update over USB). Rules come from `firmware/common/nrf51/radio.mk`, the same for both boards.
- `config.mk`: `RECEIVER = logitech` (or `old`; anything else stops the build), `ENABLE_RF24 = 1`, `RF24_UNIFYING_PROTOCOL_CONFIRMED = 1`. Command-line values win, for example `make RECEIVER=old` or `make ENABLE_RF24=0`.
- Image sizes 2026-12-16: Logitech 26,632 B, old 18,296 B, BLE only 10,368 B. Source build with `AUD-197` and `AUD-198`: Logitech 26,928 B.
- 2.4G (Logitech) is flashed since 2026-12-16 (readback identical); pairing and typing work (see [codebase README](../README.md)). Pairing as on MTKB60BLE: `Fn`+`I` switches to 2.4G ([guide](../../../mtkb60ble/guide-2.4g.md)).
- 2.4G with the `WK_PIN` pulse method (read from the code, not tested): the sleep frame and the 1 h soft idle both end in `rf24_runner_on_sleep`, which stops all radio polling; a pulse or a valid frame restarts the session through `ble_hid_resume_from_abort()` before the frame is handled.
- `make -C firmware/dk6064/nrf51 test`: runs `ram-base-check`, `elf-check` (ELF/bin vector table, `SP <= 0x20004000`, `127 KB` ceiling), `zero-comment-check`, `tests/test_pulse.c` (real `power_off.c` pulse code against register stubs), `tests/test_sleep_frame.c` (`0x12` frame keys), and `tests/test_dk6064_nrf51.c` (board pins, LED-off gating, `DK6064-1..3` advertising name, UART mode query, and RF24 channel switch when enabled; verified for both `ENABLE_RF24=1` and `ENABLE_RF24=0`).

## Hardware Registers & Notes
- Never flash this image on MTKB60BLE (UART pins swapped) and never flash the MTKB60BLE image on DK6064.
- `P0.01` proof (disassembly of `build/nrf51_ble.elf`): no `PIN_CNF[1]` (`0x704`), `OUTSET`/`OUTCLR` with mask `0x2` or `DIRSET` write exists. The only `PIN_CNF` offsets in the literal pool are `0x724` (`P0.09`) and `0x72C` (`P0.11`); `P0.00` is `0x700`.
- `0x0E` is never produced: the radio sends only `FD 01/02/03 .. FF`; the STM32 sleep frame uses `0x12`.
