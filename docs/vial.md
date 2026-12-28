# Shared Vial & VIA Protocol Reference

Both keyboards expose a 32-byte Raw HID interface (`Usage Page 0xFF60`, `Usage 0x61`) for live remapping in **Vial** (`vial-gui`, `vial.rocks`, `lotlab-lot60ble`) and **VIA** (`usevia.app`).

| Board | Default Build (`ENABLE_VIAL=1`) | VIA Build (`ENABLE_VIA=1`) | Custom Keycodes Base | Unlock Coords |
| --- | --- | --- | --- | --- |
| **MTKB60BLE** | Vial `6` / VIA `0x0009` (`mtkb60ble.uf2`) | VIA `0x000D` (`mtkb60ble-via.uf2`, Vial def/QSID/dynamic disabled) | `0x7E00` (`USER00`) | `(0,0) + (2,13)` RAM-only |
| **DK6064** | Vial `6` / VIA `0x0009` (`dk6064.uf2`) | VIA `0x000D` (`dk6064-via.uf2`, Vial def/QSID/dynamic disabled) | `0x7E00` (`USER00`) | `(0,0) + (2,13)` RAM-only |

Select exactly one configurator at build time in `firmware/common/stm32/config.mk` (`ENABLE_VIAL ?= 1`, `ENABLE_VIA ?= 0` default), or pass `ENABLE_VIAL=0 ENABLE_VIA=1` to `make`. For VIA builds in `usevia.app`, sideload `firmware/<board>/stm32/via/<board>.via-v3.json` in the Design tab.

**Unlocking in VIA builds**: because `usevia.app` has no Vial unlock dialog, hold **`ESC + Enter`** (`(0,0) + (2,13)`) for **2 s** while connected over USB (ESC LED blinks 4x `150 ms` on unlock; auto-relocks after 60 s idle, refreshed by matrix tester polls) before editing macros, running the matrix tester, or triggering `QK_BOOT` / `QK_CLEAR_EEPROM`. `kbdctl.py unlock` also works.

## Configurator Handshake Flow

```mermaid
sequenceDiagram
  participant Host as WebHID / vial-gui
  participant FW as Keyboard Raw HID (0xFF60/0x61)
  Host->>FW: 0x01 GET_PROTOCOL_VERSION
  FW-->>Host: 0x0009 (Vial) or 0x000D (VIA)
  Host->>FW: 0xFE 0x00 GET_KEYBOARD_ID
  FW-->>Host: vialProtocol (6) + 8B UID
  Host->>FW: 0xFE 0x01 / 0x02 GET_DEFINITION
  FW-->>Host: XZ-compressed vial.json chunks
  Host->>FW: 0x11 Layers · 0x0C/0x0D Macros · 0xFE 0x09 QSIDs · 0xFE 0x0D Dynamic
  FW-->>Host: Capabilities & 0xFFFF terminators
  Host->>FW: 0x12 Keymap buffer chunks (28 B)
  FW-->>Host: Full keymap loaded
```

For `usevia.app` (VIA V3), build with `ENABLE_VIAL=0 ENABLE_VIA=1`, then sideload `firmware/<board>/stm32/via/<board>.via-v3.json` in the Design tab.

---

<details>
<summary>LLM Reference — Vial v5/v6 Keycodes, Startup & macOS HID Usages</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### Vial Protocol 6 (Active on Both Boards) `[VERIFIED source: vial-gui keycodes_v6.py]`
- `MT 0x2000`, `LT 0x4000`, `TO 0x5200+l`, `MO 0x5220+l`, `DF 0x5240+l`, `TG 0x5260+l`, `QK_BOOT 0x7C00`, `QK_CLEAR_EEPROM 0x7C03`, `USERnn = QK_KB = 0x7E00+n`.
- Mouse basic codes: `0xCD..0xDF`.
- Both MTKB60BLE and DK6064 `2.x` report `vialProtocol = 6` in `0xFE 0x00`.

### Vial Protocol 5 (Legacy Reference Only) `[VERIFIED source: vial-gui keycodes_v5.py]`
- `QK_KB = USER00 = 0x5F80` (64 slots), `TO(x) = 0x5010 | x`, `DF(x) = 0x5200 | x`, `QK_BOOT 0x5C00`, `QK_CLEAR_EEPROM 0x5CDF`.
- Basic consumer range: `0xA5..0xBE` (`PWR..BRID`); mouse `0xF0..0xFF`; keyboard-page `KC__MUTE 0x7F`, `KC__VOLUP 0x80`, `KC__VOLDOWN 0x81`.
- No `KC_MCTL` / `KC_LPAD` in v5; `KC_BRMU`/`KC_BRMD` alias `KC_PAUSE`/`KC_SCROLLLOCK`.

### macOS Consumer & System Usages `[VERIFIED USB on macOS]`
- Consumer Page (`0x0C`): Mission Control `0x029F`, Launchpad `0x02A0` (`ACSoftKeyLeft`), AC Desktop Show All `0x02A2`, Spotlight / AC Search `0x0221`, Voice Command / Dictation `0x00CF`, Eject `0x00B8` (Apple `IOHIDUsageTables.h`; QMK uses `0x00CC`).
- Generic Desktop / System Control (`0x01`): **Do Not Disturb / Focus = System usage `0x009B`** (not Consumer `0x9B`).

### `vial-gui` Startup Sequence (`protocol/keyboard_comm.py`)
1. `0x01` VIA version (must return `9` for Vial mode) -> `0xFE 00` ID (`vialProtocol 0..6` + 8 B UID) -> `0xFE 01` size -> `0xFE 02` XZ definition chunks.
2. `0x11` layer count -> `0x0C` macro count -> `0x0D` macro buffer size (`0` skips buffer reads).
3. Lighting queries only if JSON `lighting != "none"` (vialrgb loop needs `0xFFFF` terminator).
4. `vialProtocol >= 4`: `0xFE 09` QMK settings query loop **until a reply word `== 0xFFFF`** (all-zero reply hangs `vial-gui`) -> `0xFE 0D 00` dynamic counts (`data[0..3]`, feature bits `data[-1]`).
5. `0x12` keymap buffer (28 B chunks) -> `0xFE 03` encoders -> `0x02 02` layout options (if `layouts.labels`).
6. `0x0E` macro buffer, tap dance / combo / key override entries (bounded by counts).

### Firmware Contracts
- `customKeycodes` in board `vial.json` must match firmware table order and are **append-only** (`USER05` / `0x7E05` = `RSVD_05` no-op).
- Never emit Vial basic codes `0xA5..0xFF` as raw keyboard HID usages (they map to system/consumer/mouse).

### Configurator Compatibility `[VERIFIED source]`
- **`vial-gui` (`0.7.5` / `aef8222`)**: accepts VIA `-1` or `9` only, Vial `-1..6` (Vial 6 does not require VIA 12). `.vil` stores keycodes by name (portable across v5/v6 except unnamed raw hex). No definition cache by UID.
- **`usevia.app` (`the-via/app` `75a7275` / `3f1ddca`)**:
  - Protocol `9` -> V2 def (`default.ts` = Vial 5); protocol `>= 11` -> V3 def (no `lighting`); protocol `12`/`13` -> `v12.ts`/`v13.ts` (= Vial 6 numbering, `0x7E00` custom base).
  - Every reply must echo sent header bytes.
  - Protocol `>= 12`: matrix state `0x02 0x03 <row_offset>` (data starts at `tx[3]`), firmware version `0x02 0x04` (u32 BE).
  - Protocol `13` requires `0x02 0x06` `KEYCODES_VERSION`: 4 B BCD BE in `tx[2..5]`, accepted `0x00000008..0x00000009` (else keycode edits blocked).
  - Configurator selection is build-time exclusive (`firmware/common/stm32/config.mk`: `ENABLE_VIAL=1 ENABLE_VIA=0` default -> `<board>.uf2`, vs `ENABLE_VIAL=0 ENABLE_VIA=1` -> `<board>-via.uf2`).
  - In VIA builds: `0xFE 0x00..0x04 / 0x09..0x0D` return all `0xFF` (eliminating `vial_def_xz` from flash and preventing Vial auto-detection), while `0xFE 0x05..0x08` unlock stays active for `kbdctl.py --unlock` and a local 2 s USB hold on `(0,0)+(2,13)` (`vial_hid_poll_local_unlock`) unlocks `usevia.app` features without host polling (60 s idle relock refreshed by `0x02 0x03` matrix polls).
  - VIA runtime parity: Vial-only dynamic engines (`combo`, `tapdance`, `override`, `alt_repeat`) and Vial-only QSIDs (`01` Grave Esc overrides, `02` combo term, `07` tapping term -> `NV_DEFAULT_TAP_TERM`, `08`/`22` tap-hold flags -> `0`) are disabled at runtime in VIA builds (`MT`/`LT`, macros, layer keys, plain `QK_REPEAT`, and `qsid_21_magic` `NKRO_TOG` remain active). Existing NV slots are preserved across Vial <-> VIA flashes unless factory-reset; saved `TD(n)` / `Alt Repeat` keycodes are inert in VIA builds.
  - `0xFD 0x11` is read-only (reports compiled mode) and `KC_USER_HOST_TOG` (`0x7E11`) is a reserved no-op.

</details>
