# DK6064 — USB, Vial & Radio Protocols

## USB identity (custom FW)
- VID `0x45D4`, PID `0x0111`, `bcdDevice 0x9103` (`1.0.3_cfw`), manufacturer `Dh 747`, product `DK6064` (kept clean; version via `bcdDevice`, `0xFD 0x10`, VIA `0x02 0x04`), serial `vial:f64c2b3c`. Stock VIA JSON used PID `0x0110`. [VERIFIED stock UF2 2026-11-28] stock firmware USB descriptor is `45D4:0111`, `bcdDevice 0x0001`, product `DK6064`, Vial UID `54f827152b663ac0`.
- IF0 shared HID (keyboard 6KRO ID1 + 5-bit LED out, system ID3 16-bit, consumer ID4 16-bit, usage max/logical max `0x02FF`); IF1 Vial Raw HID (`0xFF60/0x61`, 32 B); IF2 console HID (`0xFF31/0x74`). Uses 4/4 OTG_FS endpoints. NKRO would fit on IF0 via a new report ID (not planned; BLE path 6KRO).

## Vial / VIA
- Host-mode switch (persisted in NV v4, default Vial): `HOST_VIAL` reports VIA `0x0009`; `HOST_VIA` reports VIA `0x000D` (13) with `0x02 0x03 <off>`, `0x02 0x04` (`FW_VERSION_U32`), `0x02 0x06` (`0x00000008`), `0x03 0x05` (identify). Vial protocol **6** (v6 keycodes), UID `dc ab ba f3 1d 30 01 8f`, 5 layers × 5 × 15. Vial always reports unlocked. VIA V3 definition: `firmware/dk6064/via/dk6064.via-v3.json`.
- Definition: `firmware/dk6064/vial/dk6064.vial.json` -> XZ (CRC32, preset 9e) 1188 B in `vial_def.h` (4 unified controls: `Split Backspace`, `ISO Enter`, 5-option `Row 4`, 4-option `Row 5`).
- Vial `0xFE` subcommands handled: `00` id, `01` size, `02` def, `05` unlock status (unlocked), `06/07` unlock, `09` QMK settings query -> all `0xFF` (**required**, else Vial hangs at "Starting up"), `0A/0B` -> `tx[0]=1` unsupported, `0D` dynamic entries -> counts 0. Others -> zeros.
- Generic Vial keycode facts and macOS usages: [../vial.md](../vial.md).
- Stock UF2: VIA `0x0B` bootloader jump is a no-op -> first flash from stock needs `Fn+Enter`/`ESC`+plug.

## Vendor HID (`0xFD`, custom FW)
| Cmd | Payload | Reply |
| --- | --- | --- |
| `01` | — | telemetry v1 `<BBBBBBBBHHHIIIHBB>` @2: schema, state (0 USB,1 BLE,2 light STOP,3 deep,4 soft-lock), vbus, active_usb, override, wk, sysclk MHz, led_flags, light_ms, deep_sec, wake_ms, stops, deeps, ble_tx, rx_total, nv_slots, last_wake |
| `02` | mode 0/1/2 | override AUTO/USB/BLE |
| `03` | `<HHHB>` light, deep, wake, led | save NV |
| `04` | cmd | BLE action `04/07/08/09/0A` |
| `05` | mods, kc | synthetic tap |
| `06` | — | `[2]` n, `[3..18]` last UART RX, `[19]` 0, `[20..23]` rx_total, `[24..27]` spurious wakes, `[28..31]` soft-lock count |
| `07` | 0/1 | unlock/lock |
| `10` | — | version query (`1.0.3_cfw`): `[2]=0`, `[3..5]=maj/min/pat`, `[6]=nv`, `[7]=vial`, `[8]=host`, `[9..12]=git_hash BE`, `[13]=dirty`, `[14..16]="cfw"` |
| `11` | `0/1` | switch host mode (`0=Vial`, `1=VIA`), saves NV, blinks ESC LED (`1` or `2`) |
| `B0` (+ VIA `0B`) | — | reboot to TinyUF2 |
- Replies echo the command byte (except Vial `0xFE`). macOS hidapi: stale report right after open -> open once, drain, match echo.

## UART to nRF51822 (115200 8N1)
| Frame | Bytes |
| --- | --- |
| Keyboard | `FD 00 mods 00 k0..k5 FF` |
| Consumer | `FD 0B lo hi FF` |
| System | `FD 0C lo hi FF` |
| Action | `FD cmd 01×8 FF`: `04` unpair, `07` ch1, `08` ch2, `09` ch3, `0A` 2.4G |
- In-report commands: `0x69` battery query, `0x73` re-pair (custom FW sends them only on BLE via `ble_extra`).
- RX (nRF -> STM32): `ledFlag==1` updates Caps LED.
- BLE peripheral advertises as `DK6064_BLE<channel>` (`1915:EEEE`). Re-sending the channel command while bonded drops the link.
- Consumer usages > `0xFF` and System `0x9B` over BLE: **[UNVERIFIED]** (stock nRF51822 descriptor unknown).
