# `firmware/common/nrf51/src/nrf51_common.h`

## Purpose
Shared nRF51 constants for every board that runs the S130 v2.0.1 BLE radio firmware: S130 RAM base, NV flash layout, bond store limits, STM32 `<->` nRF51 binary UART protocol, and interrupt priorities. Each board header (`board_nrf51.h`) includes this file and adds only its pins and names. Shared modules include `board_nrf51.h`, never this file directly, except `bond_store.h` which needs only these values.

## Data Structures & Constants
| Symbol | Value | Purpose / Constraints |
| --- | --- | --- |
| `APP_RAM_BASE_ADDR` | `0x20002080UL` | Expected minimum application RAM base after `sd_ble_enable()`; must equal linker `ORIGIN(RAM)` (`make ram-base-check`) |
| `NV_FLASH_BASE` | `0x3C000UL` | Base address of 4-page NV bond store (`pages 240..243`) |
| `NV_PAGE_SIZE`, `NV_PAGE_COUNT` | `1024U`, `4U` | nRF51 flash page size (`1024 B`) and ping-pong ring depth (`4 KB`) |
| `BOND_SLOTS`, `BOND_SYS_ATTR_MAX` | `3U`, `64U` | 3 independent BLE host bond slots and max stored CCCD `sys_attr` bytes |
| `BLE_NAME_MAX` | `16U` | Longest custom BLE name in UTF-8 bytes, without the channel suffix |
| `BOND_STORE_RETRY_LIMIT` | `3U` | Flash error retries per dirty bond record before the dirty flag is dropped so sleep cannot deadlock |
| `UART_FRAME_START`, `UART_FRAME_END` | `0xFDU`, `0xFFU` | Binary UART frame delimiters |
| `UART_CMD_KEYBOARD` | `0x00U` | 11-byte 6KRO keyboard report (`FD 00 mods 00 k0..k5 FF`) |
| `UART_CMD_UNPAIR` | `0x04U` | 11-byte erase active bond slot command |
| `UART_CMD_RF_24G` | `0x05U` | 11-byte 2.4 GHz transport switch command (`FD 05 <rx_type> ... FF`, `0` = Unifying, `1` = Legacy). Active only with `ENABLE_RF24=1`; ignored otherwise |
| `UART_CMD_CH1`, `UART_CMD_CH2`, `UART_CMD_CH3` | `0x07U..0x09U` | 11-byte BLE channel select (`0..2`) |
| `UART_CMD_CONSUMER`, `UART_CMD_SYSTEM` | `0x0BU`, `0x0CU` | 5-byte 16-bit Consumer/System HID usage report |
| `UART_CMD_BATTERY` | `0x0DU` | 5-byte battery percentage (`0..100`) update |
| `UART_CMD_FORBIDDEN_DFU` | `0x0EU` | Permanently rejected DFU opcode (never implemented) |
| `UART_CMD_QUERY_MODE` | `0x10U` | 5-byte mode/Caps query |
| `UART_CMD_PAIR` | `0x11U` | 11-byte pairing-window command, parsed to `UART_MSG_PAIR` (see [uart_proto.md](./uart_proto.md)) |
| `UART_CMD_SLEEP`, `UART_SLEEP_KEY0`, `UART_SLEEP_KEY1` | `0x12U`, `0x5AU`, `0xA5U` | 5-byte sleep request `FD 12 5A A5 FF`, parsed only when `BOARD_WK_PULSE=1`; the payload bytes must match or the frame counts as `bad_frames`. `0x12` was free on both sides (radio RX used `00 04 05 07 08 09 0B 0C 0D 0E 10 11`, radio TX `01 02 03`). `0x0E` stays forbidden |
| `UART_CMD_BLE_NAME`, `UART_NAME_OP_READ`, `UART_NAME_OP_SET` | `0x13U`, `0x00U`, `0x01U` | 20-byte BLE name read/set command (see [uart_proto.md](./uart_proto.md)) |
| `UART_CMD_RADIO_UPDATE` | `0x14U` | 5-byte radio info / enter loader / confirm command (see [radio_update.md](./radio_update.md)) |
| `UART_CMD_IDLE_MODE`, `UART_IDLE_KEY` | `0x15U`, `0xA5U` | 5-byte relaxed-idle BLE connection parameter command (`FD 15 <relaxed> <relaxed ^ 0xA5> FF`) |
| `UART_TX_FLAG_CAPS`, `UART_TX_FLAG_LINK_READY`, `UART_TX_FLAG_MODE` | `0x01U..0x03U` | 4-byte `FD <flag> <val> FF` TX frames to STM32 |
| `UART_TX_FLAG_BLE_NAME` | `0x04U` | 19-byte `FD 04 <name[16]> FF` reply to STM32 |
| `UART_TX_FLAG_RADIO_INFO` | `0x05U` | 8-byte `FD 05 <board> <major> <minor> <patch> <state> FF` reply to STM32 |
| `UART_TX_CAPS_ON`, `UART_TX_CAPS_OFF` | `0x01U`, `0x02U` | Caps Lock payload bytes (`1` = on, `2` = off) |
| `UART_MODE_RF24` | `0x03U` | Mode byte reported in `FD 03 03 FF` (`UART_TX_FLAG_MODE`) when 2.4 GHz mode is active (`ENABLE_RF24=1`) |
| `APP_IRQ_PRIORITY_UART` | `1UL` | `UART0` IRQ priority (app-high level; inside the critical-region mask, `UNVERIFIED` on hardware) |
| `APP_IRQ_PRIORITY_LOW` | `3UL` | S130-compatible application interrupt priority (`0` and `2` reserved by SoftDevice) |

## Public Functions
None (constants header).

## Notes
- Values are shared by MTKB60BLE and DK6064 (same `nRF51822-QFAA`, same `S130 v2.0.1`). A board that changes the SoftDevice RAM configuration must change `APP_RAM_BASE_ADDR` and the linker `ORIGIN(RAM)` together.
- Vial/STM32 side of the same frames: `docs/mtkb60ble/codebase/proto_ble_bridge.md`.
- Matches verified `TNT-BT M V2` memory layout (`docs/mtkb60ble/codebase/nrf51/README.md`).
