# MTKB60BLE

60% wired and wireless mechanical keyboard (`STM32F401RBT6` + `"TNT-BT M V2"` `nRF51822-QFAA`) with USB 1000 Hz, Bluetooth LE (3 hosts, custom name), Logitech-Unifying-compatible 2.4 GHz, and Vial/VIA WebHID configuration.

| Unit | Path | Output | Flash Method |
| --- | --- | --- | --- |
| STM32 app | `firmware/mtkb60ble/stm32/` | `build/mtkb60ble.uf2` (`<= 64 KB`) | Plum UF2 drive `STM32F4Plum` |
| nRF51 radio app | `firmware/mtkb60ble/nrf51/` | `build/nrf51_full.hex`, `build/nrf51_radio.upd` | SWD once (`0x1B000`), then `kbdctl.py radio-flash` over USB |
| 2.4 GHz core | `firmware/common/rf24/` | Linked into nRF51 (`ENABLE_RF24=1`) | Included in radio image |

## User Guides
| Document | Description |
| --- | --- |
| [Build, flash & rollback](./flashing.md) | Build all units, flash STM32 (UF2), update/install nRF51, revert to stock |
| [2.4 GHz guide](./guide-2.4g.md) | Pair and use with a Logitech Unifying receiver via Logi Web Connect |
| [Web configurator](./web-config.md) | Vial v6, VIA, `lotlab-lot60ble` WebHID, custom keycodes |
| [Changelog](./changelog.md) | Release history and verified milestones |

## Engineering
| Document | Description |
| --- | --- |
| [Hardware](./hardware.md) | Dual-MCU topology, pinout, Plum memory map, SWD pads, safety rules |
| [Firmware design](./firmware.md) | Layered architecture, scan/debounce/USB design, CRC & fault guards |
| [Battery & power](./battery.md) | 6-state / 5-tier STOP and Deep Sleep design, voltage logs, 1000 mAh estimates |
| [Hardware troubleshooting](./hardware-debug-log.md) | Verified hardware failure modes, fixes, and voltage/current measurement |
| [nRF51 flash & rollback](./nrf51-flash-rollback.md) | SWD flash, verification, and rollback runbook for `nRF51822` |
| [2.4 GHz protocol spec](./rf24-protocol.md) | Unifying & legacy ESB framing, pairing FSM, AES-128-ECB `0xD3`, flash map |
| [Codebase docs](./codebase/README.md) | Per-module reference for STM32 and nRF51 (code has zero comments) |

Stock backups and restore instructions: [`legacy/mtkb60ble/`](../../legacy/mtkb60ble/README.md). Shared platform rules: [`docs/platform.md`](../platform.md).

---

<details>
<summary>LLM Reference — MTKB60BLE Board Summary</summary>

- **Board ID**: `1` (`BOARD_ID = 1U`). Shared code: `firmware/common/{stm32,nrf51,rf24}/`; board overrides: `firmware/mtkb60ble/{stm32,nrf51}/`.
- **STM32**: `STM32F401RBT6`, Plum UF2 `0.0.1` (`0xABCDF401`, `STM32F4Plum`, `0x08000000..0x0800BFFF` protected), app `0x08010000` (`<= 64 KB`, Sector 4, CRC-32/MPEG-2 stamped), `_estack <= 0x2000FBF0`, RAM magic `0xC220B134` @ `0x2000FC00`, NV `"MT60"` v5 in Sector 3 (`12 x 1280 B`).
- **nRF51**: `"TNT-BT M V2"` (`nRF51822-QFAA`), MBR + `S130 v2.0.1` (`0x00000..0x1AFFF` preserved), loader `0x1B000..0x1BFFF`, app `0x1C000..0x3BBFF`, record `0x3BC00..0x3BFFF`, BLE bonds `0x3C000..0x3CFFF`, RF24 bonds `0x3D000..0x3DFFF`. `PIN_UART_TX = P0.09`, `PIN_UART_RX = P0.11`, `PIN_WK = P0.00` (level-driven, `BOARD_WK_PULSE = 0`), `PIN_LED = P0.01` (`BOARD_NRF_LED = 1`).
- **USB / Configurator**: `0x1915:0x520B`, Vial v6, VIA `0x0009`/`0x000D`, unlock `(0,0)+(2,13)`.
- **Build note**: nRF51 `config.mk` defaults `ENABLE_RF24=0`; pass `ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1` for 2.4 GHz.

</details>
