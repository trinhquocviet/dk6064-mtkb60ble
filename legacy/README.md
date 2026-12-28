# Legacy: Stock Firmware Backups

Factory (vendor) firmware backup layout and restore rules. Binary images and local checksum manifests are git-ignored and kept offline.

> [!NOTE]
> Scrubbed nRF51 `FICR` and flash backups have per-device IDs, root keys, and BLE bond pages erased to `0xFF`. Raw dumps and `SHA256SUMS.local` are never committed to git.

| Board | Chip | Folder | Contents |
| --- | --- | --- | --- |
| DK6064 | `STM32F401RBT6` | [`dk6064/`](./dk6064/README.md) | Vendor `.uf2`, TinyUF2 bootloader dump, vendor config & manual |
| DK6064 | `nRF51822` (`MDBT40-P`) | [`dk6064/`](./dk6064/README.md) | 256 KB flash, `UICR`, `FICR` (local only) |
| MTKB60BLE | `STM32F401RBT6` | [`mtkb60ble/`](./mtkb60ble/README.md) | Stock dump, NV backup, repacked `stock_app_restore.uf2` |
| MTKB60BLE | `nRF51822-QFAA` (`TNT-BT M V2`) | [`mtkb60ble/`](./mtkb60ble/README.md) | Full 256 KB flash, `UICR`, `FICR` (local only) |

## Restore Rules
- Verify SHA-256 against local `SHA256SUMS.local` before any restore.
- Never copy Plum `CURRENT.UF2` back directly (the bootloader ignores relative addresses); use the repacked `stock_app_restore.uf2`.
- Restore nRF51 images over SWD only; never use UART DFU (`0x0E`).
- Restoring the stock STM32 app does not restore custom NV settings; re-import stock layouts after rollback.
