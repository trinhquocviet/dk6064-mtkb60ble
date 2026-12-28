# DK6064 Stock Firmware

| File | Content |
| --- | --- |
| `stm32/cbh401_6064_6064.uf2` | Vendor STM32 application image (TinyUF2, family `0x57755A57`) |
| `stm32/tinyuf2_bootloader_48k.bin` | TinyUF2 bootloader, `0x08000000..0x0800BFFF` (local only) |
| `nrf51/nrf51_flash_256k.bin` | Stock radio dump: MBR, `S130 v2.0.1`, stock app; data pages blanked (local only) |
| `nrf51/nrf51_uicr.bin`, `nrf51/nrf51_ficr.bin` | `UICR` and scrubbed `FICR` with per-device IDs/keys blanked (local only) |
| `vendor/DK6064-via.json` | Vendor VIA definition |
| `vendor/dk6064_vial.vil` | Stock Vial layout export |
| `vendor/DK6064使用说明.docx` | Vendor manual (Chinese) |

TinyUF2 cannot read back the installed application (`CURRENT.UF2` reads zeros), so always retain local `.uf2` backups. Never UART-DFU or mass-erase the nRF51 without a verified local SWD dump.

## Restore STM32 App
1. Hold `ESC` while plugging in USB; the `BLADEFLY` drive mounts.
2. Copy `stm32/cbh401_6064_6064.uf2` to `BLADEFLY`.

Flashing details: [`docs/dk6064/flashing.md`](../../docs/dk6064/flashing.md).
