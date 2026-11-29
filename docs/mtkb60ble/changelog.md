# MTKB60BLE Custom Firmware Changelog

Versions use `MAJOR.MINOR.PATCH_cfw` (`cfw` = custom firmware, to keep them apart from vendor versions). "Verified" means tested on real hardware.

## 1.0.3_cfw — Unified 4-control physical layout options + solder extensions (current, host-tested)

- Changed: aligned core physical layout controls with DK6064 (`Split Backspace`, `ISO Enter`, `Row 4 (Left & Right Shift)` with 5 shared core options first + 2 solder-PCB extensions `RIGHT64` and `2u LShift | 1u + 2u RShift`, and `Row 5 (Space & Bottom Row)` with 4 shared core options first + 2 solder-PCB extensions `WKL (7u Space)` and `MINILA (3u Space)`).
- Added: `Split Space | 4x1.25u` bottom-row option (physically supported on the solder PCB, previously missing from JSON); regenerated `vial_def.h` (`1376 B` XZ) and `via/mtkb60ble.via-v3.json`.
- Changed: `bcdDevice = 0x9103` (`1.0.3_cfw`), keeping USB `iProduct` clean as `MTKB60BLE`.
- Note: re-select `Row 4` and `Row 5` layout options once in Vial/VIA after upgrading because option ordering changed.

## 1.0.2_cfw — Anti-ghosting, Shared HID key-up reliability & quantum leak fix (host-tested)

- Fixed: added a pending latest-state pump for Shared HID (`EP2 IN`: Keyboard, Consumer, System) in `main.c` (drained from `tud_hid_report_complete_cb` and main loop, safe in Boot Protocol) so rapid multi-key release reports (e.g. `Tab` combos) are never dropped when `EP2 IN` is busy.
- Fixed: improved `matrix_scan_raw()` in `matrix.c` (write row LOW before switching to output, 30 µs select settle, 20 µs post-release column recovery) to prevent cross-row column bleed-through (e.g. `Esc` → `Tab`).
- Fixed: unsupported quantum keycodes (`> 0x00FF`) are now dropped in `keymap.c` instead of leaking their low byte as a raw HID key.
- Changed: `bcdDevice = 0x9102` (`1.0.2_cfw`), keeping USB `iProduct` clean as `MTKB60BLE`.

## 1.0.1_cfw — Row 4 layout clarity & matrix coordinate fix (host-tested)

- Fixed: corrected duplicate matrix coordinate `3,10` → `3,11` on `.` and `/` keys (inherited from vendor `ble60_vial.json`) and added per-layout-option coordinate uniqueness checks in `tests/test_vial_json.py`.
- Changed: consolidated Row 4 (`ZXCV`) into a single `Row 4 (Left & Right Shift)` dropdown with 7 full-15u options showing explicit Left Shift | Right Shift sizes (removing the vendor `0.75u` Z-key hack and redundant left padding, while keeping `2u LShift` 64-key support); regenerated `vial_def.h` (`1340 B` XZ) and `via/mtkb60ble.via-v3.json`.
- Changed: kept USB `iProduct` clean as `MTKB60BLE` (stable HID device name across updates) while reporting `1.0.1_cfw` via `bcdDevice 0x9101`, vendor HID `0xFD 0x10` (`mtkb60ble_cli.py info`), and VIA `0x02 0x04`.
- Note: re-select `Row 4 (Left & Right Shift)` once in Vial/VIA after upgrading because the layout label count changed.

## 1.0.0_cfw — VIA protocol 13 + Vial 6 dual-mode (host-tested)

- Added: persistent `host_mode` switch (`0 = Vial` protocol 9, `1 = VIA` protocol 13) via `HOST_TOG` (`USER17`, `0x7E11`) or `mtkb60ble_cli.py host vial|via` with ESC LED blink feedback (1 blink = Vial, 2 = VIA, 3 = VIA identify).
- Added: VIA protocol 13 handlers (`0x01 -> 0x000D`, `0x02 0x03 <row_offset>`, `0x02 0x04` firmware version, `0x02 0x06` keycodes version `0x00000008`, `0x03 0x05` device indication), `KC_MISSION_CTRL` (`0x00C1`), `KC_LAUNCHPAD` (`0x00C2`), and `firmware/mtkb60ble/via/mtkb60ble.via-v3.json` (with `"keycodes": []`).
- Added: `src/version.h`, USB product string `MTKB60BLE 1.0.0_cfw`, `bcdDevice = 0x9100`, and `0xFD 0x10` / `0xFD 0x11` vendor commands.
- Added: 8-slot Raw HID TX ring buffer + 30 ms deferred NV save to avoid dropped/shifted WebHID replies on `EP1 IN`, and fixed `0x0E` (`MACRO_GET_BUFFER`) echo preservation.
- NV storage upgraded from v1 to v2 (same 772 B slot) with automatic in-RAM v1 → v2 migration preserving existing keymaps and power settings.

## 0.9.0_cfw — first custom firmware

- 26 920 B, 106 UF2 blocks. Does not report its version over USB.
- Added: low-power states (light STOP, deep sleep, Soft-Lock), Vial protocol 6 with the stock custom-key order, macOS keys, mode toggle, low-battery warning, boot CRC check, fault guard, host CLI.
- Removed: the radio firmware-update key (`RADIO_DFU`).
- Verified: see [verification status](./verification.md).
- Known issues: locking while in Bluetooth mode with the cable plugged in leaves the radio advertising; unsupported keycodes (for example one-shot keys, macros, Grave Escape) can type a character instead of doing nothing; do not use usevia.app with this version, it writes wrong keycodes.
