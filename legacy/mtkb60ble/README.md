# MTKB60BLE Stock Firmware

## STM32F401RBT6 (`stm32/`)
| File | Content |
| --- | --- |
| `stock_app_restore.uf2` | Stock application (`71,168 B`) repacked at `0x08010000`, family `0xABCDF401` (**restore image**) |
| `CURRENT.UF2` | Raw 256 KB read from Plum UF2 drive (relative addresses — do not flash directly) |
| `sector3_stock_nv.bin` | Stock Sector 3 NV settings backup |
| `INDEX.HTM`, `PLUM_UF2.TXT` | Plum UF2 `0.0.1` drive metadata |

## nRF51822-QFAA (`nrf51/`)
| File | Content |
| --- | --- |
| `nrf51_flash_256k.bin` | Verified stock dump: MBR + `S130 v2.0.1` (`0x00000..0x1AFFF`) + stock app (`0x1B000..0x26FFF`); bond pages (`0x27000..0x3FFFF`) erased to `0xFF` |
| `nrf51_uicr.bin`, `nrf51_ficr.bin` | `UICR` (`RBPCONF=0xFFFFFFFF`) and scrubbed `FICR` (per-device `DEVICEID`, `ER`, `IR`, `DEVICEADDR` blanked to `0xFF`) |

Restore nRF51 over SWD via [`docs/mtkb60ble/nrf51-flash-rollback.md`](../../docs/mtkb60ble/nrf51-flash-rollback.md).

## Stock Settings (`stock-config/`)
Vial definition (`ble60_vial.json`, `vial_def.xz`), keymap (`keymap_raw.bin`, `keymap_decoded.json`), macros, QMK settings, and dynamic entries exported before flashing custom firmware.

## Restore STM32 App
1. Hold `ESC` (or `9`) while plugging in USB, or double-tap the reset pad; the `STM32F4Plum` drive mounts.
2. Copy `stm32/stock_app_restore.uf2` to `STM32F4Plum`.
3. Re-import the stock keymap from `stock-config/`.
