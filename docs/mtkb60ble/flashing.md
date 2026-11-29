# MTKB60BLE Build, Flash & Rollback

> [!WARNING]
> Have a restorable stock image before the first flash. Never trigger `RADIO_DFU` (`0x0E`): the Bluetooth module firmware cannot be recovered.

## Back up the stock firmware first

1. With stock firmware running, [`mtkb60ble_backup.py`](../../scripts/mtkb60ble/README.md) saves the Vial definition, keymap, macros and settings to `temp/mtkb60ble-backup/` (git-ignored), and can capture `CURRENT.UF2` from the bootloader drive.
2. `CURRENT.UF2` **cannot be copied back as it is**: its blocks use relative addresses (`0x00000000…`), which the bootloader silently ignores.
3. Extract the application part and repack it at `0x08010000` with family `0xABCDF401` using [`bin2uf2.py`](../../scripts/bin2uf2.py), for example as `temp/mtkb60ble-backup/stock_app_restore.uf2`.
4. Record the checksum of both files in your private notes under `temp/` and verify it before a restore.

## Build

Requirements: `arm-none-eabi-gcc`, `python3`, a host C compiler (`cc`).

```bash
make -C firmware/mtkb60ble clean all test
# output: firmware/mtkb60ble/build/mtkb60ble.uf2  (family 0xABCDF401, base 0x08010000, CRC-stamped, max 64 KB)
```

## Flash

1. Enter the bootloader with one of:
   - double-tap the **reset pad** (two taps within ~100 ms; works even if the app is broken),
   - `python3 scripts/mtkb60ble/mtkb60ble_cli.py boot` (custom firmware),
   - `Fn + /`,
   - hold `ESC` (or `9`) while plugging in USB.
2. The `STM32F4Plum` drive appears (with `PLUM_UF2.TXT`). It returns to the app after about 60 s.
3. Copy `mtkb60ble.uf2` to the drive, or run `mtkb60ble_cli.py flash firmware/mtkb60ble/build/mtkb60ble.uf2`. The board reboots by itself.

## Roll back to stock

1. Enter the bootloader.
2. Copy your repacked restore image to the drive.
3. The restore covers the application only. The custom firmware erases the stock settings sector on its **first save**, so afterwards restore your stock keymap from the Vial backup (or let stock re-initialise to defaults). A custom-firmware boot that never saves leaves that sector untouched.

## Safety nets

- **Boot CRC check**: the build stamps a CRC-32 and the image length into two reserved vector-table words (`0x1C`, `0x20`). A partly written or corrupted image goes back to the bootloader instead of running (~25 ms at boot).
- **Fault guard**: any CPU fault resets the keyboard. Three faults in a row, without a 10 s healthy run in between, enter the bootloader.
- **Size limit**: the app must fit in Sector 4 (64 KB). The bootloader skips blocks that already match flash and erases a sector only on its first changed block, so a larger image could be silently corrupted. The per-build CRC in block 0 guarantees the sector is erased first.
- **Last resort**: double-tap the reset pad, or use SWD (`PA13` / `PA14`).
