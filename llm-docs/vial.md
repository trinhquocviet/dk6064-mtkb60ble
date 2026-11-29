# Shared — Vial keycodes, vial-gui startup & macOS HID usages

## Vial protocol 5 (used by DK6064) — vial-gui (fetched 2026-11-27, `keycodes_v5.py` / `keycodes.py`) [VERIFIED]
- `QK_KB = USER00 = 0x5F80` (64 slots). `customKeycodes[i]` -> `USERi`; label = `shortName`, tooltip = `title`, alias = `name`.
- `QK_TO 0x5000`, `TO(x) = 0x5000 | 0x10 | x`; `QK_DEF_LAYER 0x5200`, `DF(x) = 0x5200 | x`; `QK_BOOT 0x5C00`; `QK_CLEAR_EEPROM 0x5CDF`.
- Basic consumer range: `KC_PWR A5, SLEP A6, WAKE A7, MUTE A8, VOLU A9, VOLD AA, MNXT AB, MPRV AC, MSTP AD, MPLY AE, MSEL AF, EJCT B0, MAIL B1, CALC B2, MYCM B3, WSCH B4, WHOM B5, WBAK B6, WFWD B7, WSTP B8, WREF B9, WFAV BA, MFFD BB, MRWD BC, BRIU BD, BRID BE`; mouse `F0..FF`; keyboard-page `KC__MUTE 0x7F, KC__VOLUP 0x80, KC__VOLDOWN 0x81`.
- No `KC_MCTL/KC_LPAD` in v5. `KC_BRMU/KC_BRMD` are aliases of `KC_PAUSE/KC_SCROLLLOCK`.

## Vial protocol 6 (`keycodes_v6`, used by MTKB60BLE)
- `MT 0x2000`, `LT 0x4000`, `TO 0x5200+l`, `MO 0x5220+l`, `DF 0x5240+l`, `TG 0x5260+l`, `QK_BOOT 0x7C00`, `QK_CLEAR_EEPROM 0x7C03`, `USERnn = QK_KB 0x7E00+n` (source: vial-gui `keycodes_v6.py`).
- Protocol version is reported in `0xFE 00`; DK6064 reports 5, MTKB60BLE reports 6.

## macOS consumer usages (Apple `IOHIDUsageTables.h` vs QMK `report.h`)
- Apple `IOHIDUsageTables.h`: Eject `0x00B8` (QMK uses `0x00CC`). `0x02A0` = `ACSoftKeyLeft` (QMK `KC_LAUNCHPAD` sends it); `0x02A2` = `ACDesktopShowAllApplications`. Mission Control `0x029F`, AC Search `0x0221`, Voice Command `0x00CF`. **Do Not Disturb = Generic Desktop (System Control) usage `0x9B`**, not Consumer `0x9B` (System `0x9B` toggles Focus on macOS [VERIFIED hardware 2026-11-27, USB]; consumer-page `0x9B` did nothing; lotlab-nrf52-keyboard uses `ACTION_USAGE_SYSTEM(0x9B)`). Launchpad `0x02A0` works on macOS [VERIFIED hardware].
- Verified on macOS over USB (DK6064 0.4.0_cfw, 2026-11-27): Mission Control `0x029F`, Launchpad `0x02A0`, Spotlight `0x0221`, Dictation `0x00CF`, Eject `0x00B8` (consumer), Do Not Disturb System Control `0x9B`, Lock/Screenshot combos. Pending: all of them over BLE.

## vial-gui startup sequence (`protocol/keyboard_comm.py` reload)
1. `0x01` VIA version (must be 9) · `0xFE 00` id (Vial proto 0–6) · `0xFE 01` size · `0xFE 02` def blocks
2. `0x11` layers · `0x0C` macro count · `0x0D` macro buffer size (0 -> no buffer reads)
3. lighting queries only if JSON `lighting` set (vialrgb effect loop needs a `0xFFFF` terminator)
4. proto ≥ 4: `0xFE 09` QMK settings query loop **until a reply word == 0xFFFF** (all-zero reply = infinite loop) · `0xFE 0D 00` dynamic counts (`data[0..3]`, feature bits `data[-1]`)
5. `0x12` keymap buffer (28 B chunks) · `0xFE 03` per encoder · `0x02 02` layout options if `layouts.labels`
6. macro buffer `0x0E`, tap dance / combo / key override entries (bounded by counts)

## Firmware implications
- Custom keycodes must be listed in the board JSON `customKeycodes` in the same order as the firmware table (append-only after release).
- Vial v5 has no Mission Control / Launchpad keycodes -> custom keycodes sending consumer `0x029F` / `0x02A0`.
- Never emit Vial basic codes `0xA5–0xFF` as raw keyboard usages (they are system/consumer/mouse).

## vial-gui 0.7.5 compatibility [VERIFIED source, 2026-11-28]
- Accepts VIA protocol `-1` or `9` only; Vial protocol `-1..6`. Vial 6 does **not** need VIA 12.
- `.vil` stores keycodes by name, so it loads across protocol 5/6; codes without a name are saved as hex and change meaning. Different UID only triggers a confirmation prompt.
- No keyboard-definition cache by UID: definition is read from the device on every load.
- Mouse basic codes differ: v5 `F0..FF`, v6 `CD..DF`.

## Known issue (both firmwares) [VERIFIED host probe, 2026-11-28]
- Unhandled quantum codes (`GESC`, `OSL`, `OSM`, `TT`, macros) fall through to `add_hid_key((uint8_t)kc)` and send their low byte as a key (e.g. `KC_GESC` types `s`). Not fixed yet; fix = raw key only when `kc <= 0x00FF`.

## usevia.app compatibility [VERIFIED source `the-via/app` 75a7275; NOT tested on hardware]
- Protocol `9` -> V2 definition + `default.ts` keycodes, identical values to Vial 5. Protocol `>= 11` -> V3 definition; `12` -> `v12.ts`, equal to Vial 6 except MIDI codes (custom `0x7E00`).
- Today: DK6064 (VIA 9 + v5) should work by sideloading `dk6064.vial.json` as V2 (Settings: Show Design tab; Design: Use V2 definitions). **MTKB60BLE (VIA 9 + v6) must not be used with usevia: wrong keycodes get written.**
- V2 definition fields allowed: `name, vendorId, productId, lighting, matrix, layouts, customKeycodes` (+ optional features); V3 drops `lighting`.
- Every reply must echo the sent bytes. Protocol 12: matrix state `0x02 0x03 <offset>`, data from byte 3; firmware version `0x02 0x04` (u32 BE).
- Protocol 9 custom keycode range `0x5F80..0x5F8F` (16 max). usevia offers `KC_MCTL 0xC1`, `KC_LPAD 0xC2` (firmware drops them).
- vial-gui needs VIA 9, usevia v6 support needs VIA 12 => cannot satisfy both with one reported value; planned: RAM-only host-mode switch.

## VIA protocol 13 (latest, `the-via/app` 75a7275, 2026-11-19) [VERIFIED source; not tested on hardware]
- Keycode table `v13.ts` = `v12.ts` (= Vial 6 numbering) with lighting names changed (`UG_*`, `RM_*`).
- Requires `0x02 0x06` KEYCODES_VERSION: 4 bytes BCD big-endian in `tx[2..5]`, accepted `0x00000008..0x00000009`; otherwise VIA refuses keycode assignment.
- Also reads `0x02 0x04` firmware version (u32 BE); matrix state takes a row offset (protocol >= 12), data from `tx[3]`.
- Custom definitions sideloaded in the Design tab are stored per browser.
- DK6064 plan (dual Vial + VIA 13 via host-mode switch, needs Vial 6 numbering): `tasks/2026-11-28-dk6064-via-vial-plan/plan.md` (local).

