# DK6064 Protocols (USB, Vial/VIA & UART)

DK6064 `2.x` uses the shared `cfw2` USB, Vial v6, VIA, vendor `0xFD`, and `USART1` radio protocol stack (identical to MTKB60BLE; see [../vial.md](../vial.md) and [../mtkb60ble/web-config.md](../mtkb60ble/web-config.md)), plus the DK6064-specific `FD 12` radio sleep frame.

## Protocol Summary (`2.x` Firmware)

| Interface / Link | Specification |
| --- | --- |
| **USB Identity** | VID `0x45D4`, PID `0x0111`, product `DK6064`, `bcdDevice 0x92xx`, serial `vial:f64c2b3c` |
| **IF0 Shared HID** | 6KRO (Report 1) / 21-byte NKRO (Report 2) + System Control (Report 3) + Consumer Control (Report 4), 1000 Hz |
| **IF1 Raw HID** | `Usage Page 0xFF60`, `Usage 0x61`, 32 B — build-time exclusive VIA `0x0009` (Vial v6, default) or `0x000D` (VIA 13), plus vendor `0xFD` |
| **Security Unlock** | RAM-only locked at boot; hold `(0,0) + (2,13)` for `2 s` (via Vial prompt, `kbdctl.py unlock`, or local USB chord in VIA builds) |
| **Custom Keycodes** | Shared append-only `USER00..18` (`0x7E00+n`, `0x7E05` = no-op) |
| **BLE Name & Radio Update** | `0xFD 0x12` custom BLE name (`DK6064-1/-2/-3` default); `0xFD 0x13` USB radio loader updates |
| **Radio UART (`USART1`)** | `PA9` TX / `PA10` RX (`115200 8N1`, `0xFD..0xFF`), plus DK6064 pulse-sleep frame `FD 12 5A A5 FF` |

---

<details>
<summary>LLM Reference — DK6064 Protocols, Stock Keymap, Layout Packing & Legacy cfw1</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### 1. `2.x` Protocol Deltas vs MTKB60BLE
- **USB**: `0x45D4:0x0111` (single-source from `dk6064.vial.json` -> `usb_id.h`), serial `vial:f64c2b3c`, Vial UID `dc ab ba f3 1d 30 01 8f`.
- **BLE Name (`0xFD 0x12`) `[VERIFIED]`**: UART `FD 13 <0=read,1=set> <name[16]> FF`, reply `FD 04 <name[16]> FF`; advertises `<name>-1/-2/-3` (default `DK6064-1/-2/-3`).
- **Radio Update (`0xFD 0x13`) `[VERIFIED]`**: UART `FD 14 <op> <op^0xA5> FF`, reply `FD 05 <board=2> <ver[3]> <state> FF`; loader frames use `0xFB`.
- **Pulse-Mode Sleep Frame (`BOARD_WK_PULSE = 1`)**: STM32 sends `FD 12 5A A5 FF` to sleep the radio instead of holding `PA15` LOW after HIGH.

### 2. Layout Options (`2.0.5_cfw+`, NV v5) `[VERIFIED host tests]`
4 controls matching `1.0.3_cfw`; `layout_options` bit packing (default `0x4F`): bit `6` Split Backspace, bit `5` ISO Enter, bits `4..2` Row 4, bits `1..0` Row 5.
- **Row 4**: `0` 2.25u+2.75u, `1` 2.25u+1u/1.75u/1u, `2` 1.25u/1u+2.75u, `3` 1.25u/1u+1u/1.75u/1u, `4` 2u+3x1u right (64-key).
- **Row 5**: `0` 6.25u+4x1.25u, `1` 6.25u+5x1u, `2` split Space+4x1.25u, `3` split Space+5x1u.
- **Migration**: NV v3/v4 (5-bit stock packing from `2.0.0..2.0.4`, default `0x15`) converts once at load to v5 (`0x4F`).
- **Stock 5-option VIA JSON (`legacy/dk6064/vendor/DK6064-via.json`, PID `0x0110`) `[VERIFIED]`** — explains v3/v4 bit packing (reverse order: bit 4 Split Backspace -> bit 0 Spaces 5 key):

| Opt | Label | Choice 0 | Choice 1 |
| --- | --- | --- | --- |
| 0 | Split Backspace | `(0,13)` 2u Backspace | `(0,13)` 1u Backspace + `(0,14)` Grave |
| 1 | ISO Enter | ANSI: `(1,13)` `\` + `(2,13)` 2.25u Enter | ISO: `(2,12)` `#` + `(2,13)` tall Enter, no `(1,13)` |
| 2 | Split Spaces | `(4,7)` 6.25u Space | `(4,4)`, `(4,7)`, `(4,8)` Space |
| 3 | Left Move | `(3,1)` present, no `(3,12)` | `(3,12)` present, no `(3,1)` |
| 4 | Spaces 5 key | `(4,10)`, `(4,11)`, `(4,13)`, `(4,14)` | adds `(4,12)` |

- **Space & Soft-Lock coords**: Space at `(4,4)`, `(4,7)` (always visible), `(4,8)`; `U` at `(1,7)`.

### 3. Stock Default Keymap (`[VERIFIED]` from stock STM32 binary `0x0801A616`)
Little-endian `u16`, stride `150 B` (`5x15`, Layers 0–1 stored, Layers 2–4 empty/`KC_NO`). Values: HID usages (`0x0004..0x00E7`), `0x0001` = transparent, `0x004C` = Delete, `0x5101` = `MO(1)` (`Inference`: old QMK `0x5100 | n`). Custom `2.x` default keymap replaces stock intercepted `F17..F23` and `(3,10)` `F24` with shared `USER00..18` custom keycodes at the same positions (`(4,7) 0x5C00 -> QK_BOOT`, `0x5CE6`/`0x5CE8 -> KC_TRNS`).

**Stock Layer 0 (base)**:
| Row | c0 | c1 | c2 | c3 | c4 | c5 | c6 | c7 | c8 | c9 | c10 | c11 | c12 | c13 | c14 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| r0 | 0029 | 001E | 001F | 0020 | 0021 | 0022 | 0023 | 0024 | 0025 | 0026 | 0027 | 002D | 002E | 002A | 0035 |
| r1 | 002B | 0014 | 001A | 0008 | 0015 | 0017 | 001C | 0018 | 000C | 0012 | 0013 | 002F | 0030 | 0031 | 0000 |
| r2 | 0039 | 0004 | 0016 | 0007 | 0009 | 000A | 000B | 000D | 000E | 000F | 0033 | 0034 | 0031 | 0028 | 0000 |
| r3 | 00E1 | 0031 | 001D | 001B | 0006 | 0019 | 0005 | 0011 | 0010 | 0036 | 0037 | 0038 | 0000 | 00E5 | 004C |
| r4 | 00E0 | 00E3 | 00E2 | 0000 | 002C | 0000 | 0000 | 002C | 002C | 0000 | 00E6 | 00E7 | 5101 | 0000 | 0000 |

**Stock Layer 1 (Fn)**:
| Row | c0 | c1 | c2 | c3 | c4 | c5 | c6 | c7 | c8 | c9 | c10 | c11 | c12 | c13 | c14 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| r0 | 0035 | 003A | 003B | 003C | 003D | 003E | 003F | 0040 | 0041 | 0042 | 0043 | 0044 | 0045 | 004C | 0001 |
| r1 | 5CE6 | 0014 | 0052 | 0008 | 0015 | 0017 | 001C | 0018 | 006D | 006E | 006F | 002F | 0030 | 004C | 0000 |
| r2 | 5CE8 | 0050 | 0051 | 004F | 0009 | 000A | 000B | 000D | 000E | 000F | 0072 | 0034 | 0031 | 0028 | 0000 |
| r3 | 00E1 | 0031 | 001D | 001B | 0006 | 0019 | 0005 | 0011 | 0010 | 0071 | 0073 | 006C | 0000 | 00E5 | 004C |
| r4 | 0000 | 00E3 | 00E2 | 0000 | 0000 | 0000 | 0000 | 5C00 | 0000 | 0000 | 0000 | 00E3 | 5101 | 0000 | 0000 |

- **Stock intercepted `F17..F23`** (`[VERIFIED]` jump table `0x08010CD6`): `F17 (0x6C)` @ `(3,11)` = USB/BLE toggle; `F18 (0x6D)` @ `(1,8)` = 2.4G (`0x0A`); `F19 (0x6E)` @ `(1,9)` = BLE2 (`0x08`); `F20 (0x6F)` @ `(1,10)` = BLE3 (`0x09`); `F22 (0x71)` @ `(3,9)` = unpair; `F23 (0x72)` @ `(2,10)` = BLE1 (`0x07`). `F21` and `F24 (0x73)` are **not** intercepted by the stock binary; custom `2.x` maps `(3,10)` (`F24`) to `BT_PAIR`.

### 4. Legacy `1.0.3_cfw` (`cfw1` backend in `kbdctl.py`)
- `bcdDevice 0x9103`, IF2 Console HID (`0xFF31/0x74`), always reported unlocked, `0xFE 0x09` replied all `0xFF`, `0xFE 0x0D` counts `0`.
- Vendor `0xFD`: `01` telemetry v1 (`<BBBBBBBBHHHIIIHBB>` @2), `02` transport override, `03` `<HHHB>` power NV, `04` BLE action `04/07/08/09/0A`, `05` synth tap, `06` UART RX diag, `07` lock/unlock, `10` version, `11` host mode (`0=Vial,1=VIA`), `B0` TinyUF2 reboot.
- Stock vendor descriptor `[VERIFIED]`: `45D4:0111`, `bcdDevice 0x0001`, Vial UID `54f827152b663ac0`, VIA `0x0B` ignored. Stock BLE advertised `DK6064_BLE<ch>` (`1915:EEEE`) and supported `0x69` battery / `0x73` re-pair in-report bytes.

</details>
