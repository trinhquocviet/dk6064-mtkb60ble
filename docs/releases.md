# Release Bundles Guide

Each GitHub release tag publishes **11 assets** built automatically by `.github/workflows/release.yml`: **8 firmware bundles** (4 variants × 2 boards), **`SHA256SUMS.txt`**, and GitHub's 2 automatic `Source code` archives (`zip` / `tar.gz`).

> [!IMPORTANT]
> Pick the archive that matches your exact keyboard (`mtkb60ble-*` or `dk6064-*`). **Never cross-flash** radio images between boards — their nRF51 UART TX/RX pins are swapped (`P0.09` / `P0.11`).

## Choosing the Right Release Zip

All bundles include **USB (1000 Hz)** and **3-host BLE** by default. Choose based on your preferred configurator and whether you use a Logitech Unifying 2.4 GHz receiver:

| Asset (`<board>` = `mtkb60ble` or `dk6064`) | Configurator | Wireless Modes | Typical Size | Best For |
| --- | --- | --- | --- | --- |
| `<board>-<tag>-vial.zip` | **Vial v6** (`vial.rocks`, `vial-gui`, `kb-config.viettr.work`) | USB + BLE | `~71 KB` | Most users who want full Vial features without 2.4 GHz |
| `<board>-<tag>-via.zip` | **VIA 13** (`usevia.app`) | USB + BLE | `~66 KB` | Users who prefer lightweight VIA 13 without 2.4 GHz |
| `<board>-<tag>-vial-unifying.zip` | **Vial v6** | USB + BLE + **2.4 GHz Unifying** | `~103–104 KB` | Full features including encrypted Logitech Unifying 2.4 GHz |
| `<board>-<tag>-via-unifying.zip` | **VIA 13** | USB + BLE + **2.4 GHz Unifying** | `~98–99 KB` | Lightweight VIA 13 + encrypted Logitech Unifying 2.4 GHz |

- The **`*-unifying.zip`** bundles are larger (`~+32 KB`) because the nRF51 image includes the encrypted Logitech-Unifying-compatible 2.4 GHz stack alongside BLE.
- **Vial vs VIA**: Vial builds are larger (`~50 KB` STM32) because they embed the XZ Vial definition, dynamic engines (Tap Dance, Combos, Key Overrides, Alt Repeat), and QMK Settings. VIA builds (`~44–45 KB` STM32) strip those out, keep saved NV data intact, and support a local **`2 s` USB `ESC + Enter` hold** to unlock macros and the matrix tester in `usevia.app`.

## Files Inside Each Zip

| File inside `.zip` | Target Chip | Purpose / How to Flash |
| --- | --- | --- |
| `<board>-vial.uf2` or `<board>-via.uf2` | `STM32F401RBT6` | Main keyboard firmware. Copy to UF2 drive (`STM32F4Plum` / `BLADEFLY`) or run `kbdctl.py flash <file>.uf2 --unlock`. |
| `<board>.vial.json` or `<board>.via-v3.json` | Host configurator | Keyboard definition. Auto-embedded in Vial builds; **required to sideload** in `usevia.app` Design tab for VIA builds. |
| `<board>-nrf51-ble[-unifying]-full.hex` | `nRF51822` | **First-time SWD install & recovery** (4 KB loader + radio app + record at `0x1B000..0x3BFFF`). Requires a **3.3 V GPIO / SWD reader** (`SWDIO`, `SWCLK`, `GND` — any 3.3 V adapter works, no specific probe required). |
| `<board>-nrf51-ble[-unifying]-radio.upd` | `nRF51822` | **USB radio update** (requires the loader from `*-full.hex` already installed). Run `kbdctl.py radio-flash <file>.upd --unlock` over USB-C; pairings and BLE name are preserved. |

## Quick Workflow

1. **Verify download integrity**:
   ```bash
   sha256sum -c SHA256SUMS.txt
   ```
   (On macOS: `shasum -a 256 -c SHA256SUMS.txt`.)
2. **Back up stock firmware offline** before flashing for the first time (see [legacy/README.md](../legacy/README.md)).
3. **Flash STM32** (USB UF2): follow [MTKB60BLE flashing](./mtkb60ble/flashing.md) or [DK6064 flashing](./dk6064/flashing.md).
4. **Flash nRF51 radio**:
   - First time only (SWD): write `*-full.hex` after erasing `0x1B000` length `0x21000` — never erase the full chip or `0x00000..0x1AFFF` ([MTKB60BLE SWD runbook](./mtkb60ble/nrf51-flash-rollback.md) · [DK6064 SWD bring-up](./dk6064/swd-bringup.md)).
   - Subsequent updates (USB): run `kbdctl.py radio-flash *-radio.upd --unlock` while plugged into USB-C.
5. **If upgrading from a radio build without 2.4 GHz to with 2.4 GHz (or vice versa)**: choose the matching `*-unifying.zip` or standard `.zip` and update the nRF51 chip.

> [!WARNING]
> Always detach the SWD probe and disconnect the battery for `>= 5 s` after any SWD session to clear Debug Interface Mode (`~4–5 mA` idle leak).

---

<details>
<summary>LLM Reference — CI Release Contract & Asset Matrix</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### Workflow Contract (`.github/workflows/release.yml`) `[VERIFIED]`
- **Trigger**: `on.push.tags: ['*']` and `workflow_dispatch` (does not run on branch pushes or PRs).
- **Version resolution**: strips optional `mtkb60ble-`, `dk6064-`, `v` prefixes and `_cfw` suffix; passes `FW_VERSION=X.Y.Z` to both STM32 builds when each field is `0..15` (otherwise empty, falling back to `board.h`).
- **Permissions & non-destructive publish**: `build` job uses `contents: read`; `release` job uses `contents: write` without `actions/checkout` (passes `-R "${{ github.repository }}"` to every `gh release` command). If the tag release already exists, title/body and existing assets are preserved and only missing files are uploaded; otherwise `gh release create --generate-notes` runs.
- **Total release assets**: `11` (`8` `.zip` bundles + `SHA256SUMS.txt` covering `*.zip` + `2` GitHub auto-generated source archives).
- **Legacy backend**: `RECEIVER=old` is excluded from CI release builds; only `ENABLE_RF24=0` (BLE only) and `ENABLE_RF24=1 RECEIVER=logitech RF24_UNIFYING_PROTOCOL_CONFIRMED=1` (BLE + encrypted Unifying) are packaged.

### Asset Composition Formula
For `board` in `{mtkb60ble, dk6064}`:
- `vial`: `{board}-vial.uf2` + `{board}.vial.json` + `{board}-nrf51-ble-full.hex` + `{board}-nrf51-ble-radio.upd`
- `via`: `{board}-via.uf2` + `{board}.via-v3.json` + `{board}-nrf51-ble-full.hex` + `{board}-nrf51-ble-radio.upd`
- `vial-unifying`: `{board}-vial.uf2` + `{board}.vial.json` + `{board}-nrf51-ble-unifying-full.hex` + `{board}-nrf51-ble-unifying-radio.upd`
- `via-unifying`: `{board}-via.uf2` + `{board}.via-v3.json` + `{board}-nrf51-ble-unifying-full.hex` + `{board}-nrf51-ble-unifying-radio.upd`

</details>
