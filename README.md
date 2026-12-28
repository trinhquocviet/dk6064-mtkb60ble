# DK6064 & MTKB60BLE Custom Firmware

Open-source bare-metal firmware, host CLI, and documentation for tri-mode wireless mechanical keyboards built on **STM32F401RBT6** + **nRF51822**.

## Project Goal

Replace stock firmware on both chips (STM32 main MCU + nRF51 radio) with a clean-room C11 codebase delivering:
- Low-latency `1000 Hz` USB scanning (`5×15`) and multi-month wireless battery life.
- Out-of-the-box WebHID remapping (**Vial** or **VIA 13**, chosen at build time).
- Tri-mode wireless (USB, 3-host BLE with custom name, Logitech-Unifying-compatible 2.4 GHz) and safe USB radio updates while preserving factory bootloaders and SoftDevice.

## Supported Keyboards (Tested)

| Board | Hardware | Tested Status |
| --- | --- | --- |
| **MTKB60BLE** | MCU: `STM32F401RBT6` (256 KB Flash / 64 KB RAM)<br/>Radio: `nRF51822-QFAA` (`"TNT-BT M V2"`, `S130 v2.0.1`)<br/>Bootloader: Plum UF2 `0.0.1` (`0xABCDF401`)<br/>USB: `0x1915:0x520B` | **Verified**: USB 1 kHz, Vial/VIA, 3-host BLE + custom name, 2.4 GHz Unifying, USB radio loader, standby battery logs |
| **DK6064** | MCU: `STM32F401RBT6` (256 KB Flash / 64 KB RAM)<br/>Radio: `nRF51822-QFAA` (Raytac `MDBT40-P`, `S130 v2.0.1`)<br/>Bootloader: TinyUF2 `0.8.0` (`0x57755A57`)<br/>USB: `0x45D4:0x0111` | **Active testing**: USB 1 kHz, Vial/VIA, BLE + custom name, 2.4 GHz Unifying, USB radio loader, daily battery logs; deep-sleep soak in progress |

> [!IMPORTANT]
> Never cross-flash radio images between boards — nRF51 UART TX/RX pins are swapped (`P0.09` / `P0.11`).

## Documentation

Every guide under `docs/` has a concise **Human guide** (top) and a collapsed **`LLM Reference`** (bottom).

- **Shared**: [Docs Index, Build & Config](docs/README.md) · [Releases Guide](docs/releases.md) · [Platform](docs/platform.md) · [Vial & VIA](docs/vial.md) · [Tools & `kbdctl.py`](docs/codebase/README.md) · [Stock Backups](legacy/README.md) · [LLM Skill](.agents/skills/dk6064-mtkb60ble/SKILL.md)
- **MTKB60BLE**: [Overview](docs/mtkb60ble/README.md) · [Build & Flash](docs/mtkb60ble/flashing.md) · [Hardware](docs/mtkb60ble/hardware.md) · [Firmware](docs/mtkb60ble/firmware.md) · [2.4 GHz](docs/mtkb60ble/guide-2.4g.md) · [Battery](docs/mtkb60ble/battery.md) · [Web Config](docs/mtkb60ble/web-config.md) · [nRF51 SWD](docs/mtkb60ble/nrf51-flash-rollback.md) · [Codebase](docs/mtkb60ble/codebase/README.md) · [Changelog](docs/mtkb60ble/changelog.md)
- **DK6064**: [Overview](docs/dk6064/README.md) · [Build & Flash](docs/dk6064/flashing.md) · [Hardware](docs/dk6064/hardware.md) · [SWD Bring-Up](docs/dk6064/swd-bringup.md) · [Firmware](docs/dk6064/firmware.md) · [Battery](docs/dk6064/battery.md) · [Protocols](docs/dk6064/protocols.md) · [Codebase](docs/dk6064/codebase/README.md)

> [!NOTE]
> **Hardware prerequisite (GPIO / SWD reader)**: STM32 updates work over USB UF2, but **first-time nRF51 radio installation, full backups, and brick recovery require a 3.3 V GPIO / SWD reader/programmer** (`SWDIO`, `SWCLK`, `GND`). Any 3.3 V SWD-capable adapter works — you do **not** need Farpatch or a specific debug probe (e.g., ST-Link V2, DAPLink / CMSIS-DAP, J-Link, Raspberry Pi / SBC GPIO with OpenOCD, FT232H, RP2040, or Black Magic Probe).

## Features & Optimizations

- **Tri-mode connectivity**: `1000 Hz` USB (6KRO / NKRO), 3-host BLE with custom device name, and encrypted Unifying-compatible 2.4 GHz.
- **Vial / VIA 13 support**: build-time selectable Vial v6 (default) or lightweight VIA 13; full remapping, macros, and layout options.
- **USB radio updates & safety**: 4 KB nRF51 loader for USB radio updates (`kbdctl.py`), STM32 boot CRC-32 check, 3-fault recovery guard, and RAM-only unlock.
- **Low-power & scan optimization**: 6-state / 5-tier STOP + nRF51 `System OFF` power manager, `1 kHz` scan with symmetric debounce, BLE wake FIFO, `-Os -flto` flash budget, and wear-levelled NV storage.

Full build flags, CLI usage, and configuration details live in [docs/README.md](docs/README.md#configuration--build-options).

### Web Configurator & JSON Downloads

- **Custom Web Configurator**: [kb-config.viettr.work](https://kb-config.viettr.work) (WebHID: keymap, BLE name, power settings, diagnostics)
- **Standard Configurators**: [vial.rocks](https://vial.rocks) / `vial-gui` (Vial builds) · [usevia.app](https://usevia.app) (VIA builds — sideload `.via-v3.json` in the Design tab)

| Board | Vial JSON | VIA V3 JSON |
| --- | --- | --- |
| **MTKB60BLE** | [mtkb60ble.vial.json](firmware/mtkb60ble/stm32/vial/mtkb60ble.vial.json) | [mtkb60ble.via-v3.json](firmware/mtkb60ble/stm32/via/mtkb60ble.via-v3.json) |
| **DK6064** | [dk6064.vial.json](firmware/dk6064/stm32/vial/dk6064.vial.json) | [dk6064.via-v3.json](firmware/dk6064/stm32/via/dk6064.via-v3.json) |

### Release Variants

Each release tag includes 4 `.zip` bundles per board (`mtkb60ble` / `dk6064`), each containing STM32 `.uf2`, nRF51 `.hex` + `.upd`, and the matching JSON definition (plus `SHA256SUMS.txt`):

| Bundle (`<board>-<tag>-*.zip`) | Configurator | Wireless Modes | Dynamic Features |
| --- | --- | --- | --- |
| `*-vial.zip` | **Vial v6** | USB + BLE | Full (Tap Dance, Combos, Overrides, Alt Repeat, QMK Settings) |
| `*-via.zip` | **VIA 13** (sideload JSON) | USB + BLE | Lightweight (macros & keymap; `ESC + Enter` `2 s` USB unlock) |
| `*-vial-unifying.zip` | **Vial v6** | USB + BLE + **2.4 GHz Unifying** | Full (same as `*-vial.zip` + encrypted 2.4 GHz radio stack) |
| `*-via-unifying.zip` | **VIA 13** (sideload JSON) | USB + BLE + **2.4 GHz Unifying** | Lightweight (same as `*-via.zip` + encrypted 2.4 GHz radio stack) |

Details & zip contents: [docs/releases.md](docs/releases.md).

## Battery Estimation Report (~1000 mAh Reference)

Combined wireless estimates normalized to a **`1000 mAh` Li-Po cell** (`~850 mAh` usable, voltage slope `~0.86 V / 100% SoC`, sensitivity `0.60–1.00 V`):

| Usage Profile | Basis | Est. Avg Draw (`Inference`) | Est. Runtime (~1000 mAh) |
| --- | --- | --- | --- |
| **Standby (idle)** | Observed standby logs (`-0.0009` to `-0.0015 V/day`) | `~0.9–2.5 mAh/day` (`~37–106 µA`) | **~11–18+ months** |
| **Light–Standard daily (`15–60 min/day` / `4 h/day` intermittent)** | `300 s` Deep Sleep model | `~2.6–6.5 mAh/day` (`~106–270 µA`) | **~4–11 months** |
| **Heavy daily (`> 6–8 h/day`)** | Observed heavy-use log (`-0.0093 V/day`) & `8–10 h/day` model | `~7–22 mAh/day` (`~0.29–0.90 mA`) | **~1.3–4 months** (`~39–129 days`) |

Detailed logs and models: [MTKB60BLE](docs/mtkb60ble/battery.md) · [DK6064](docs/dk6064/battery.md).

> [!NOTE]
> - **Self-discharge excluded**: estimates reflect electrical draw only and do not include Li-Po self-discharge (`~2–5%/month`), which caps real standby life.
> - **Battery quality variance**: usable capacity, internal resistance, PCM leakage, and aging introduce significant variance between cells.
> - **Voltage-only basis**: observed figures come from open-circuit voltage readings (no series µA measurement yet). Unplug the battery for `>= 5 s` after SWD to clear debug latches (`~4–5 mA` leak).

## Repository Structure

```text
.
├── .agents/skills/dk6064-mtkb60ble/   Tracked repo LLM skill
├── docs/                              Human + collapsed LLM Reference docs (shared, mtkb60ble/, dk6064/)
├── firmware/
│   ├── third_party/                   Vendored CMSIS, TinyUSB, nRF51 S130 & nrfx headers
│   ├── common/                        Shared stm32/, nrf51/ (+ 4 KB loader), rf24/
│   └── {mtkb60ble,dk6064}/            Per-board stm32/ and nrf51/ builds
├── legacy/                            Stock backup docs & configs (binary images ignored)
└── scripts/                           Host CLI (kbdctl.py + kbd/) & build/verify tools
```

## License

Licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [LICENSE](LICENSE). Vendored third-party components and interoperability credits keep their own terms in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Disclaimer

- Provided **"as is"** without warranty; building or flashing firmware is **at your own risk**. Back up stock STM32 and nRF51 (`256 KB` + `UICR`/`FICR`) images offline first.
- **Hardware limits**: `3.6 V` max; never connect probe `3V3` with USB-C or battery attached; never UART-DFU (`0x0E`), mass-erase (`ERASEALL`), overwrite bootloaders/SoftDevice, or cross-flash radio images.
- Independent community project, unaffiliated with any keyboard, chip, configurator, or receiver vendor. All trademarks belong to their respective owners.
