# Scripts

| Script | Scope | Purpose |
| --- | --- | --- |
| [`bin2uf2.py`](./bin2uf2.py) | Shared (STM32F401 + UF2) | Pack an app `.bin` into `.uf2`. DK6064 default: TinyUF2 family `0x57755A57`, `<= 64 KB`. MTKB60BLE: `--family 0xABCDF401 --max-size 0x10000 --sp-max 0x2000FBF0`. Always refuses images below the base `0x08010000` or with a stack overlapping the bootloader magic |
| [`gen_vial_def.py`](./gen_vial_def.py) | Shared | Board Vial JSON → `vial_def.h` (XZ + UID): `gen_vial_def.py <board.vial.json> <vial_def.h> --uid <16 hex>` |
| [`stamp_image.py`](./stamp_image.py) | MTKB60BLE | Write CRC-32 and length into the image for the boot self-check |
| [`dk6064/dk6064_cli.py`](./dk6064/dk6064_cli.py) | DK6064 | Host CLI (info, telemetry, power settings, Soft-Lock, BLE commands, bootloader, flash). Linux hidraw / macOS hidapi |
| [`mtkb60ble/mtkb60ble_cli.py`](./mtkb60ble/mtkb60ble_cli.py) | MTKB60BLE | Host CLI for the custom firmware (info, status, battery, power, BLE, lock, boot, UF2-validating flash). See [`mtkb60ble/README.md`](./mtkb60ble/README.md) |
| [`mtkb60ble/mtkb60ble_backup.py`](./mtkb60ble/mtkb60ble_backup.py) | MTKB60BLE | Read-only backup of the stock firmware settings and `CURRENT.UF2` |

Makefiles call shared scripts via `SCRIPTS := ../../scripts`.
