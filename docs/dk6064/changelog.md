# DK6064 Custom Firmware Changelog

All versions dated 2026-11-27. "Verified" means tested on the real board.

Versions use `MAJOR.MINOR.PATCH_cfw` (`cfw` = custom firmware, to keep them apart from vendor versions). Builds up to 0.4.0 cannot report their version over USB. Numbers used before the restart:

| Old | New | Old | New |
| --- | --- | --- | --- |
| v1 | 0.1.0 | v2.3.1 | 0.3.1 |
| v2 | 0.2.0 | v2.3.2 | 0.3.2 |
| v2.1 | 0.2.1 | v2.3.3 | 0.4.0 |
| v2.3 | 0.3.0 | v2.2 | never released |

Known issue in versions up to `0.4.0_cfw`: keycodes the firmware does not support (for example one-shot keys, macros, Grave Escape) can type a letter instead of doing nothing (fixed in `0.5.0_cfw`).

## 1.0.3_cfw — Unified 4-control physical layout options (current, host-verified)

- Changed: unified physical layout controls across DK6064 and MTKB60BLE into the same 4-item structure (`Split Backspace`, `ISO Enter`, `Row 4 (Left & Right Shift)` with 5 aligned options starting with ANSI, and `Row 5 (Space & Bottom Row)` merging `Split Spaces` + `Right Mods 5 key` into 4 full-15u options); regenerated `vial_def.h` (`1188 B` XZ) and `via/dk6064.via-v3.json`.
- Changed: `bcdDevice 0x9103` (`1.0.3_cfw`), keeping USB `iProduct` clean as `DK6064`.
- Note: re-select `Row 4` and `Row 5` layout options once in Vial/VIA after upgrading because label ordering and bit packing changed.

## 1.0.2_cfw — Anti-ghosting & Shared HID key-up reliability (host-verified)

- Fixed: added a pending latest-state pump for Shared HID (`EP2 IN`: Keyboard, Consumer, System) in `main.c` (drained from `tud_hid_report_complete_cb` and main loop, safe in Boot Protocol) so rapid multi-key release reports (e.g. `Tab` combos) are never dropped when `EP2 IN` is busy.
- Fixed: improved `matrix_scan_raw()` in `matrix.c` (write row LOW before switching to output, 30 µs select settle, 20 µs post-release column recovery) to prevent cross-row column bleed-through (e.g. `Esc` → `Tab`).
- Changed: `bcdDevice 0x9102` (`1.0.2_cfw`), keeping USB `iProduct` clean as `DK6064`.

## 1.0.1_cfw — Row 4 layout clarity & VIA Raw HID / V3 fixes (host-verified)

- Changed: consolidated Row 4 (`ZXCV`) into a single `Row 4 (Left & Right Shift)` dropdown with 5 full-15u options showing explicit Left Shift | Right Shift sizes (keeping `2u LShift` 64-key support); regenerated `vial_def.h` (`1136 B` XZ) and `via/dk6064.via-v3.json`.
- Fixed: added an 8-slot Raw HID TX ring buffer + immediate TX pump + 30 ms deferred NV save/reset in `main.c` to eliminate `usevia.app` off-by-1 `Receiving incorrect response for command` errors.
- Fixed: `via/dk6064.via-v3.json` now emits `"keycodes": []` when `"lighting": "none"`, clearing the `usevia.app` Design tab `qmk_lighting` warning.
- Added: per-layout-option matrix coordinate uniqueness check in `tests/test_vial_json.py`.
- Changed: kept USB `iProduct` clean as `DK6064` (stable HID device name across updates) while reporting `1.0.1_cfw` via `bcdDevice 0x9101`, vendor HID `0xFD 0x10` (`dk6064_cli.py info`), and VIA `0x02 0x04`.
- Note: re-select `Row 4 (Left & Right Shift)` once in Vial/VIA after upgrading because the layout label count changed.

## 1.0.0_cfw — Vial 6 & VIA protocol 13 (host-verified)

- Changed: upgraded keycode numbering to **Vial protocol 6** (`MT 0x2000`, `TO 0x5200`, `MO 0x5220`, `DF 0x5240`, `TG 0x5260`, `QK_BOOT 0x7C00`, `EE_CLR 0x7C03`, `USER 0x7E00`) and NV format to **v4** with automatic v1/v2/v3 → v4 keymap migration.
- Added: persistent **host-mode switch** (`HOST_VIAL` default on first boot, `HOST_VIA` via `HOST_TOG` / `USER16`, `0xFD 0x11`, or `dk6064_cli.py host vial|via`, with ESC LED blink feedback: 1 = Vial, 2 = VIA).
- Added: **VIA protocol 13** support in `HOST_VIA` (`0x01` → `0x000D`, `0x02 0x03 <offset>` row-offset matrix state, `0x02 0x04` firmware version, `0x02 0x06` keycodes version `0x00000008`, `0x03 0x05` identify with 3 ESC LED blinks).
- Changed: USB identity `DK6064 1.0.0_cfw`, `bcdDevice 0x9100`.
- Changed: replaced `dk6064.via-v2.json` with V3 definition [`firmware/dk6064/via/dk6064.via-v3.json`](../../firmware/dk6064/via/dk6064.via-v3.json).

## 0.5.0_cfw — VIA V2 support, key leak fix & version identity (host-verified)

- Fixed: unsupported quantum keycodes (e.g. `KC_GESC`, `OSL`, `OSM`, `TT`, macros) are ignored instead of emitting their low byte as a raw HID key.
- Added: firmware version source (`src/version.h`), `bcdDevice 0x9050`, USB product string `DK6064 0.5.0_cfw`, vendor HID `0xFD 0x10` version query, and `dk6064_cli.py info` version reporting.
- Added: new random Vial UID (`dcabbaf31d30018f`).
- Added: `KC_MCTL` (`0x00C1`) -> `0x029F` and `KC_LPAD` (`0x00C2`) -> `0x02A0` consumer usages for VIA Media keys on macOS.
- Added: `scripts/gen_via_def.py`, `firmware/dk6064/via/dk6064.via-v2.json`, `scripts/via_probe.py`, and [`docs/dk6064/usevia.md`](./usevia.md).

## 0.4.0_cfw — Do Not Disturb fixed (running on hardware)

- 24 192 B, 95 UF2 blocks.
- Fixed: `MAC_DND` now sends usage `0x9B` on the **System Control** report (Generic Desktop page), like `lotlab-nrf52-keyboard`. 0.3.0–0.3.1 sent `0x9B` on the Consumer page, which is not Do Not Disturb; 0.3.2's `Ctrl+Opt+Cmd+F6` workaround is removed (no macOS shortcut needed).
- Verified on macOS (USB): every macOS key works — Mission Control, Launchpad, Spotlight, Dictation, Do Not Disturb (toggles Focus), Lock Screen, Screenshot, Eject.

## 0.3.2 — Do Not Disturb workaround (superseded)

- 24 240 B, 95 UF2 blocks.
- Changed: `MAC_DND` (USER13) sends `Ctrl + Opt + Cmd + F6` instead of consumer `0x009B`, which macOS ignored (observed on hardware). Assign the shortcut once in macOS. Keycode number unchanged, saved keymaps keep working.

## 0.3.1 — Vial startup fix

- 24 176 B, 95 UF2 blocks.
- Fixed: Vial (web and desktop) hung at "Starting up..." because the QMK Settings query returned zeros; it now returns `0xFFFF` (no settings). QMK settings get/set report unsupported; tap dance/combo/key override counts are 0.
- Verified on the board: settings query replies `ff ff …`, Vial definition 984 B, 5 layers.

## 0.3.0 — macOS keys, key-conflict fixes

- 24 148 B, 95 UF2 blocks. Verified over Raw HID.
- Added: seven macOS keys in the Vial User tab (Mission Control, Launchpad, Spotlight, Dictation, Do Not Disturb, Lock Screen, Screenshot).
- Changed: wireless/lock commands are named Vial keys (`0x5F80`–`0x5F88`) instead of F14–F24; settings are converted automatically. Real F13–F24 now reach the host.
- Changed: Battery query and Pair are sent to the radio only, never to a USB host.
- Changed: Vial definition — PID `0x0111`, no Lighting tab, renamed layout options. Source JSON is now tracked in the repo.
- Fixed: `EE_CLR` (`0x5CDF`) and `TO(x)` keycodes; added `DF(x)`.
- Fixed: Vial media/app keys (Calculator, Mail, browser keys, Eject …) no longer send wrong key usages; tap and modifier combos never emit consumer codes as keys.
- Fixed: two tap keys released together no longer lose the first tap.
- Fixed: ISO extra keys send `#~` / `\|` codes.
- Fixed: no STOP while a settings save is pending.
- Verified: Vial definition on the chip equals the source JSON; Layer 1 converted to the new codes; power settings kept.
- Not yet verified: macOS reaction to each consumer code, consumer codes over Bluetooth.

## Unnumbered experiment — never released

Experimental Win/Mac mode; replaced by 0.3.0 before any board ran it.

## 0.2.1 — Soft-Lock hardening (verified on a Linux host)

- 22 856 B, 90 UF2 blocks.
- No matrix scan on RTC wakes in Soft-Lock; stuck-`U` back-off 2 → 30 s.
- RTC/EXTI clean-up on STOP entry and exit.
- Spurious-wake and Soft-Lock counters in telemetry.
- Verified: USB desk lock and unlock, Bluetooth typing on channel 3, settings kept across flashes.

## 0.2.0 — Soft-Lock (verified on a Linux host)

- 22 748 B, 89 UF2 blocks.
- `Fn + Caps Lock` Soft-Lock with `Space + U` unlock and `H`/`J` trap keys; wake on `U` row only.
- Settings format v1 → v2 conversion; CLI `lock` / `unlock`.
- Verified: remote bootloader jump, settings conversion, USB desk lock, Bluetooth typing.

## 0.1.0 — first custom firmware (verified on a Linux host)

- 21 328 B, 84 UF2 blocks.
- 50 ms STOP, 16 MHz HSI on battery, 300 s deep sleep, analog unused pins, wear-levelled settings, Vial/VIA, vendor HID, CLI.
- Verified: USB typing, settings persistence, Bluetooth pairing and typing.

## Never verified on hardware (all versions)

- Battery current in any state.
- Soft-Lock wake with the USB cable unplugged.
