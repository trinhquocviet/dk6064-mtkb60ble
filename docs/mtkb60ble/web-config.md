# Web Configurator Compatibility (Vial, VIA & `lotlab-lot60ble`)

MTKB60BLE works out of the box with **[kb-config.viettr.work](https://kb-config.viettr.work)** ([`lotlab-lot60ble`](https://github.com/trinhquocviet/lotlab-lot60ble)), **Vial** (`vial-gui`, `vial.rocks`), and **VIA** (`usevia.app`) over WebHID without device-name hacks.

```mermaid
flowchart LR
  Web["Browser WebHID<br/>(Vial / VIA / lotlab-lot60ble)"] -->|"IF1 Raw HID 0xFF60/0x61 (32 B)"| Vial["vial_hid.c<br/>VIA 0x0009/0x000D · Vial 6 · 0xFD"]
  Vial -->|Read/Write| NV["Sector 3 NV v5<br/>(12 x 1280 B)"]
  Vial -->|0xFD 0x04 / Unlock| Bridge["ble_bridge.c<br/>USART1 0xFD..0xFF"]
  Bridge --> NRF["nRF51822 Radio<br/>(0x0E blocked)"]
```

## Supported Features

| Feature | Support | Persistence |
| --- | --- | --- |
| **Keymap & Layers** | `5` layers (`L0..L4`), `5x15` matrix, live single-key and buffer R/W | Sector 3 NV v5 |
| **Layout Options** | 4 controls: Split Backspace, ISO Enter, Row 4 (7 choices), Row 5 (6 choices) | Sector 3 NV v5 |
| **QMK / Vial v6 Keycodes** | Basic HID, Modifiers, `MT`, `LT`, `TO/MO/DF/TG`, `QK_BOOT`, `USER00+` | Runtime + NV |
| **Macros** | `8` Vial v2 macros (`256 B` buffer) | Sector 3 NV v5 |
| **Dynamic Entries** | Vial build only: `8` Tap Dance, `8` Combos, `4` Key Overrides, `4` Alt Repeat (inert in VIA build; NV kept intact) | Sector 3 NV v5 |
| **QMK Settings** | Vial build: Grave Esc, Combo/Tapping Term, Tap-Hold/Permissive Hold, Magic/NKRO; VIA build: `NKRO_TOG` only | Sector 3 NV v5 |
| **Matrix Tester** | Live 5-row switch bitmask (unlock-gated) | RAM live state |
| **Security Unlock** | RAM-only locked by default; hold `(0,0) + (2,13)` for 2 s (Vial prompt, `kbdctl.py unlock`, or local USB chord in VIA builds; auto-relocks after 60 s idle or USB reset) | RAM only |
| **Custom BLE Name** | Up to 16 UTF-8 bytes (`<name>-1/-2/-3`) via `0xFD 0x12` or `kbdctl.py ble-name` | nRF51 bond page |
| **Backup & Bootloader** | `.vil` export/import, factory reset (`0x0A`), UF2 jump (`0x0B`), both unlock-gated | Sector 3 / RAM magic |

## Custom Keycodes (Append-Only)

Slots `USER00..07` (`0x7E00..0x7E07`) preserve stock order so saved layouts remain compatible:

| Code | Name | Action |
| --- | --- | --- |
| `0x7E00..02` | `BT_CH1..3` | Switch BLE host 1..3 (`USART1 0x07..0x09`) |
| `0x7E03` | `RF_24G` | Switch to 2.4 GHz Unifying mode (`USART1 0x05`) |
| `0x7E04` | `BT_UNPAIR` | Clear active BLE or 2.4 GHz bond (`USART1 0x04`) |
| `0x7E05` | `RSVD_05` | **Reserved no-op** (replaces banned `RADIO_DFU`) |
| `0x7E06` | `SOFT_LOCK` | Enter Deep Sleep Soft-Lock (`Space+U` 3 s or USB wakes) |
| `0x7E07` | `BATT_Q` | Query battery level & blink ESC LED |
| `0x7E08+` | Extensions | `MODE_TOG`, `BT_PAIR`, macOS keys (`MAC_MCTL..MAC_SHOT`), `HOST_TOG` (reserved no-op), `NKRO_TOG` |

---

<details>
<summary>LLM Reference — WebHID, USB Descriptors, Vendor 0xFD & USART1 Contract</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### 1. USB Descriptors & Interfaces (`STM32F401RBT6`, TinyUSB FS)
- **VID / PID**: `0x1915:0x520B` (generated from `vial.json` -> `usb_id.h`), `bcdDevice = 0x9xxx` (`0x9220` = `2.2.0`), `iProduct = "MTKB60BLE"`, `iSerial = "vial:<uid>"`.
- **IF0 — Shared HID (`EP2 IN`, 32 B, 1000 Hz)**: Report `1` 6KRO (Report `0` in Boot Protocol), Report `2` NKRO (`1 B` mods + `21 B` bitmap `0x00..0xA7`, USB-only), Report `3` System Control, Report `4` Consumer Control.
- **IF1 — VIA / Vial Raw HID (`EP1 IN/OUT`, 32 B, 1000 Hz)**: `Usage Page = 0xFF60`, `Usage = 0x61`, `Report ID = 0x00`.

### 2. WebHID Handshake (`[VERIFIED]` in `via-vial-protocol.ts`)
1. `0x01` `GET_PROTOCOL_VERSION`: returns `0x0009` (Vial build, `ENABLE_VIAL=1`) or `0x000D` (VIA 13 build, `ENABLE_VIA=1`).
2. `0xFE 0x00` `GET_KEYBOARD_ID`: in Vial builds returns `vialProtocol = 6` (`u32 LE`) + `keyboardUid` (`u64 LE`, `4C423036424B544D`); in VIA builds returns all `0xFF`.
3. `0xFE 0x01` / `0xFE 0x02`: in Vial builds returns XZ-compressed (`FD 37 7A 58 5A 00`) `5x15` `vial.json` (`lighting: "none"`); in VIA builds returns all `0xFF`.

### 3. Configurator Details & Upstream Web Issues
- **Layout options (`0x02`/`0x03`)**: 16-bit `layout_options` (`0x0008` default): bit 7 Split Backspace, bit 6 ISO Enter, bits 5..3 Row 4, bits 2..0 Row 5. 2u Backspace = `(0,14)`; `(0,13)` used only with Split Backspace.
- **Dynamic entries (`0xFE 0x0D`, Vial build only)**: 8 Tap Dance (`10 B`), 8 Combos (`10 B`), 4 Key Overrides (`10 B`), 4 Alt Repeat (`6 B`). Compiled out and inert at runtime in VIA builds (`NV` slots preserved across mode switches unless factory-reset).
- **QMK Settings (`0xFE 0x09..0x0C`, Vial build only)**: QSIDs `1` (1 B Grave Esc), `2` (2 B Combo Term), `7` (2 B Tapping Term), `8` (1 B Tap-Hold) / `22` (1 B Permissive Hold, synced with `QSID 8 bit0`), `21` (4 B Magic/NKRO at `bit7`). VIA builds ignore QSIDs `1/2/7/8/22` (fixed `200 ms` tapping term, default Grave Esc) while keeping `NKRO_TOG` (`qsid_21_magic`).
- **Security Lock (`0xFE 0x05..0x08` + VIA local chord)**: RAM-only locked at boot; unlock `(0,0)+(2,13)` held `2000 ms` continuous (`10 s` abandoned expiry for host-polled unlock; VIA builds also unlock locally over USB with 4x `150 ms` ESC LED blink and require release to re-arm); auto-relocks on USB reset/suspend/unplug or `60 s` idle (refreshed by matrix tester polls).
- **Matrix tester (`0x02 0x03`)**: live 5-row MSB-first bitmask (`tx[2..11]` in Vial build, `tx[3..12]` in VIA 13 build).
- **Known upstream `lotlab-lot60ble` (`70d0339`) web bugs** `[VERIFIED]`:
  - `WEB-01`: macro save displays success while locked even when firmware replies `tx[0] = 0xFF` (workaround: unlock first).
  - `WEB-02` *(resolved by build-time VIA mode)*: previously, runtime VIA toggle kept `0xFE 0x00` active so sites mis-detected Vial and read matrix state from `tx[2]` instead of `tx[3]`; build-time `ENABLE_VIA=1` rejects `0xFE 0x00..0x04 / 0x09..0x0D` with `0xFF`, eliminating the mismatch.

### 4. Vendor `0xFD` HID (`0xFF60/0x61`, 32 B)
- `0x01` Status/Ping (`state`, flags, `override`, `sysclk_mhz`, `led_flags`, `last_wake_src`, `nv_slots_used`, timers, `stop_count`, `deep_sleep_count`, `forced_sleep_count`, `ble_tx_frames`, `uart_rx_total`; `uptime_ms` via `0x02 0x01`).
- `0x02` Transport override (`0xFF` read, `0..2` set gated).
- `0x03` Power/LED/debounce: 6 B read `FD 03 FF FF FF FF` (returns `ls, ds, bw, lf, db, dbf, slow_idle_sec`); 11 B write (gated; `slow_idle_sec` read-only).
- `0x04` Radio action allowlist `{0x04, 0x07, 0x08, 0x09, 0x0A}` (`0x0E` rejected).
- `0x08` Battery telemetry (`pct`, `vdda_mv`, `vref_raw`, `sample_count`, `last_ble_tx_pct`).
- `0x09` Fault guard (`BKP1R..BKP4R`), `0x0A` LED test, `0x0C` ADC probe, `0x10` CFW version, `0x11` Host mode (read-only: `0=Vial`, `1=VIA`; writes return `0xFF`), `0x12` BLE name (`2.2.0+`), `0x13` Radio info/update (`2.2.0+`), `0xB0` UF2 bootloader (unlock-gated), `0xB1` App reboot (unlock-gated).

### 5. `USART1` Radio Frames (`PA9/PA10`, `115200 8N1`, `0xFD ... 0xFF`)
- **STM32 -> nRF**: `FD 00 mods 00 k0..k5 FF` (6KRO), `FD 0B lo hi FF` (Consumer), `FD 0C lo hi FF` (System), `FD 0D pct 00 FF` (Battery %, clamped `>= 5`), `FD <04|05|07|08|09|0A|10|11> ... FF` (`0x0E` permanently banned), `FD 13 <op> <name[16]> FF` (BLE name: `0` read, `1` set), `FD 14 <op> <op^0xA5> FF` (radio loader: `0` info, `1` enter loader, `2` confirm).
- **nRF -> STM32**: `FD 01 <01|02> FF` (Caps LED: `1` on, `2` off), `FD 02 <ch> FF` (encrypted link-ready hint), `FD 03 <rMode> FF` (`0..2` BLE ch, `3` 2.4G ack, `4` ESB), `FD 04 <name[16]> FF` (BLE name reply), `FD 05 <board> <maj> <min> <pat> <state> FF` (radio info).

</details>
