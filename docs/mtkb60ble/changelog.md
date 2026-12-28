# MTKB60BLE Changelog

## 2.2.0_cfw (unreleased)

- **Custom Bluetooth device name**: up to 16 UTF-8 bytes, advertised as `<name>-1`, `-2`, `-3` per host; set via `kbdctl.py ble-name` or WebHID `0xFD 0x12`. Requires updated STM32 + nRF51 images; pairings are preserved.
- **USB radio firmware updates**: `kbdctl.py radio-flash <file>.upd --unlock` and `radio-info` using a 4 KB loader installed once via SWD (`nrf51_full.hex`). Validates board ID, CRC-32, and preserves pairings.
- **Power improvements**: BLE Deep Sleep wake ESC LED reduced from `5 s` to `1.5 s` (cold boot and Soft-Lock unlock keep `5 s`); radio sleeps cleanly after configurator commands in Soft-Lock/forced-BLE; loader v3 wakes on UART RX when `WK_PIN` is high without a valid radio app.
- **Build-time exclusive Vial / VIA configurator** (`firmware/common/stm32/config.mk`): selects either Vial (default, `mtkb60ble.uf2`) or VIA 13 (`ENABLE_VIAL=0 ENABLE_VIA=1`, `mtkb60ble-via.uf2`, ~5.3 KB smaller). VIA builds add a local 2 s USB `ESC + Enter` hold unlock, disable Vial-only dynamic engines and QSIDs (`01/02/07/08/22`) while keeping NV intact, and make `HOST_TOG` (`0x7E11`) a reserved no-op.

## 2.1.2_cfw (unreleased)

- **Vial/VIA layout restored**: restored the full 4-control layout definition (2u Backspace at `(0,14)`, split Space, 64-key, RIGHT64, MINILA); one-time NV v5 migration preserves saved layout options.
- Generated `via/mtkb60ble.via-v3.json` for `usevia.app` automatically in `make`.

## 2.1.1_cfw (unreleased)

- **1 kHz scan timing**: reduced loop overhead so 48 MHz scans stay well inside 1 ms (accurate `delay_us`, single VBUS read per tick, reduced settle time, tick-safe `__WFI()`).
- **Symmetric `5 ms` debounce default**: rejects short electrical noise pulses on ungrounded switch plates (migrated once in NV v4; eager mode still selectable via `--debounce-flags 1`).
- **Wireless fixes**: forced-BLE held keys no longer clear on USB suspend; BLE reconnect queue clears on switch to USB; 2.4 GHz channel search keeps HFCLK on across all 24 channels (`+4 dBm`), and NV page erases are deferred to idle.

## 2.1.0_cfw (unreleased)

- Added vendor command `0xFD 0xB1` (app reboot without entering bootloader, unlock-gated).
- Unified host CLI `scripts/kbdctl.py` for both MTKB60BLE and DK6064 (`info`, `version`, `unlock`, `reboot`, `flash`).

## 2.0.0_cfw (unreleased)

- **Clean-room bare-metal C11 rewrite**: TinyUSB `0.17.0`, 1 kHz `5x15` scan, 6-state / 5-tier STOP power manager, Vial v6 + VIA `0x0009`/`0x000D`, vendor `0xFD` HID, `NKRO_TOG`, hardware CRC-32 boot check, 3-fault recovery guard, Sector 3 wear-levelled NV (`"MT60"`).
- **Custom nRF51 `S130 v2.0.1` radio**: 3-host BLE HID fixing stock sleep/UART leaks, plus optional Logitech-Unifying-compatible 2.4 GHz (`ENABLE_RF24=1`).
- **USB identity**: uses stock `0x1915:0x520B` (`bcdDevice 0x92xx`).

## 1.0.3_cfw and earlier

Archived legacy codebase (preserved in git `main` at commit `b66f16e`).

---

<details>
<summary>LLM Reference — MTKB60BLE Version & NV Migration Map</summary>

| Version | `bcdDevice` | NV Version | Key Changes / Hardware Verification |
| --- | --- | --- | --- |
| `2.2.0_cfw` | `0x9220` | v5 | `0xFD 0x12` BLE name, `0xFD 0x13` / loader v3 USB radio update, `1.5 s` Deep Sleep wake LED |
| `2.1.2_cfw` | `0x9212` | v5 | 4-control layout definition (`0x0008` default), `via-v3.json` generation, one-time v4->v5 layout conversion |
| `2.1.1_cfw` | `0x9211` | v4 | 1 kHz loop fix, symmetric `5 ms` debounce default, RF24 24-ch HFCLK sweep + `+4 dBm` + idle erase |
| `2.1.0_cfw` | `0x9210` | v3 | `0xFD 0xB1` app reboot, unified `kbdctl.py` |
| `2.0.0_cfw` | `0x9200` | v3 | Ground-up C11 STM32 + nRF51 rewrite, stock `0x1915:0x520B`, `"MT60"` `12 x 1280 B` slots (no v2 migration) |

- **Hardware-verified on board type `[VERIFIED]`**: USB typing, Vial/VIA, NV persistence, BLE 3-host + Caps LED, `Space+U` Soft-Lock unlock, stock round trip, 2 h BLE soak, 2.4 GHz Unifying pairing + encrypted typing (~2,500 events), post-POR Deep Sleep standby logs (`< 0.005 V/day`).
- **Open**: isolated board `Iq`, series current per state, full BLE/2.4G/sleep soak on `2.2.0_cfw` loader build.

</details>
