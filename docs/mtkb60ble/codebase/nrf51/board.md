# `firmware/mtkb60ble/nrf51/src/board_nrf51.h`

## Purpose
MTKB60BLE board values for the shared nRF51 radio firmware. The file includes the shared constants (`firmware/common/nrf51/src/nrf51_common.h`, see [common.md](../../../common/codebase/nrf51/common.md)) and defines only what differs per board: pins and BLE names. Shared modules find this header through `-Isrc` in `firmware/mtkb60ble/nrf51/Makefile`.

## Data Structures & Constants
| Symbol | Value | Purpose / Constraints |
| --- | --- | --- |
| `PIN_WK` | `0U` (`P0.00`) | Wake/sleep input from STM32 `PA15` (HIGH = awake, LOW = sleep) |
| `PIN_LED` | `1U` (`P0.01`) | `LCTRL` advertising status LED (active HIGH) |
| `BOARD_NRF_LED` | `1` | `PIN_LED` is wired and driven by `power_off.c` |
| `BOARD_WK_PULSE` | `0` | Level method: HIGH = awake, LOW 20 ms = sleep; the `0x12` sleep frame is not parsed |
| `PIN_UART_TX` | `9U` (`P0.09`) | `UART0` TXD to STM32 `PA10` (`USART1_RX`) |
| `PIN_UART_RX` | `11U` (`P0.11`) | `UART0` RXD from STM32 `PA9` (`USART1_TX`) |
| `BOARD_NAME` | `"MTKB60BLE"` | Base BLE name. Channel names are `BOARD_NAME "-1..3"`; the 2.4G Unifying keyboard name uses it too |
| `BOARD_NAME_LEN` | `sizeof(BOARD_NAME) - 1U` (`9`) | Length of `BOARD_NAME` without NUL |
| `BOARD_ID` | `1U` | Board number in the radio image header (`1` MTKB60BLE, `2` DK6064). The loader and `kbdctl.py` refuse an image for another board |
| `BOARD_RADIO_VERSION_MAJOR`, `BOARD_RADIO_VERSION_MINOR`, `BOARD_RADIO_VERSION_PATCH` | `2, 2, 0` | Radio version, the same as the STM32 version of the release; read by `scripts/radio_image.py` |
| `BOARD_MFG_NAME` | `"MTKB60BLE"` | DIS Manufacturer Name string (`0x2A29`) |

## Board Contract
A new board's `board_nrf51.h` must define every symbol above with the same types and meaning, and must not change the shared constants.

## Hardware Registers & Notes
- Matches verified `TNT-BT M V2` pinout (`docs/mtkb60ble/hardware.md`).
- `PIN_LED` drives `LCTRL` on MTKB60BLE. Boards without that LED must keep the pin disconnected.
