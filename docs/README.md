# Documentation

Documentation for **DK6064-MTKB60BLE**. Every guide page is split into two parts:
1. **Human guide** (top): concise overview, tables, diagrams, and procedures.
2. **LLM Reference** (bottom, collapsed `<details>`): token-dense technical facts, addresses, registers, wire frames, and invariants tagged `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, or `Inference`.

```mermaid
flowchart LR
  Root["docs/README.md"] --> Shared["Shared: platform.md · vial.md · codebase/"]
  Root --> MTKB["docs/mtkb60ble/ (Active)"]
  Root --> DK["docs/dk6064/ (Active, in testing)"]
  Root --> Legacy["legacy/ (Stock backups)"]
```

| Section | Guides |
| --- | --- |
| **Shared** | [Platform](./platform.md) · [Vial & VIA protocols](./vial.md) · [Release bundles](./releases.md) · [Shared tools & codebase](./codebase/README.md) |
| **MTKB60BLE** | [Overview](./mtkb60ble/README.md) · [Build & flash](./mtkb60ble/flashing.md) · [2.4 GHz guide](./mtkb60ble/guide-2.4g.md) · [Hardware](./mtkb60ble/hardware.md) · [Firmware design](./mtkb60ble/firmware.md) · [Battery](./mtkb60ble/battery.md) · [Web configurator](./mtkb60ble/web-config.md) · [Codebase](./mtkb60ble/codebase/README.md) · [Changelog](./mtkb60ble/changelog.md) |
| **DK6064** | [Overview](./dk6064/README.md) · [Hardware](./dk6064/hardware.md) · [SWD bring-up](./dk6064/swd-bringup.md) · [Firmware design](./dk6064/firmware.md) · [Build & flash](./dk6064/flashing.md) · [Battery](./dk6064/battery.md) · [Protocols](./dk6064/protocols.md) · [Legacy firmware](./dk6064/legacy-firmware.md) |
| **Stock firmware** | [legacy/](../legacy/README.md) |

## Configuration & Build Options

### Build-Time Configurator (`firmware/common/stm32/config.mk`)
Select **exactly one** configurator (`ENABLE_VIAL=1 ENABLE_VIA=0` by default; both outputs coexist without `clean`):
- **Vial v6 (default -> `build/<board>.uf2`, `~49–50 KB`)**: 5 layers, 4-control layout options, macros, Tap Dance, Combos, Key Overrides, Alt Repeat, QMK Settings (`VIA_PROTOCOL_VERSION = 0x0009`).
- **VIA 13 (`ENABLE_VIAL=0 ENABLE_VIA=1` -> `build/<board>-via.uf2`, `~44–45 KB`)**: strips Vial definitions, dynamic engines, and Vial-only QSIDs (`01/02/07/08/22`), preserves NV across flashes, and enables a local `2 s` USB `ESC + Enter` hold unlock for `usevia.app` (`VIA_PROTOCOL_VERSION = 0x000D`).

### Power, Scan & Radio Configuration
- **Power (6-state / 5-tier)**: `16 MHz` HSI VOS3 on battery (`48 MHz` PLL on USB), STM32 `STOP (LPDS | FPDS | LPLVDS)` after `50 ms` idle with unused pins Analog, nRF51 `sd_power_system_off()` after `300 s` idle (`deep_sleep_sec`), Soft-Lock (`Space + U` 3 s).
- **Scan & NV**: `5×15` 1 kHz scan (`~16k / 48k` cycles per `ms` at `48 MHz`, tick-safe `__WFI()`), symmetric `5 ms` debounce default, 32-event BLE reconnect FIFO, wear-levelled Sector 3 NV v5 (`12 × 1280 B` slots, idle-gated writes/compaction).
- **Safety & Radio**: hardware CRC-32/MPEG-2 boot check, 3-fault bootloader recovery guard, RAM-only security unlock (`(0,0) + (2,13)`), 4 KB nRF51 USB loader (`0x1B000`, `kbdctl.py radio-flash`), custom UTF-8 BLE name (`<name>-1/-2/-3`), and optional 2.4 GHz Unifying (`ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1`).

### Quick Build & CLI
Requirements: `arm-none-eabi-gcc`, `python3` (`pytest`, `ruff`, `hidapi`), host `cc` with AddressSanitizer.

```bash
make -C firmware/mtkb60ble/stm32 clean all test
make -C firmware/mtkb60ble/stm32 all test ENABLE_VIAL=0 ENABLE_VIA=1
make -C firmware/mtkb60ble/nrf51 clean all test ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1
python3 scripts/kbdctl.py info
python3 scripts/kbdctl.py flash firmware/mtkb60ble/stm32/build/mtkb60ble.uf2 --unlock
```

### Web Configurators & JSON Definitions
- **Custom Web Configurator**: [kb-config.viettr.work](https://kb-config.viettr.work) (WebHID: keymap, BLE name, power settings, diagnostics)
- **Standard Configurators**: [vial.rocks](https://vial.rocks) / `vial-gui` (Vial builds) · [usevia.app](https://usevia.app) (VIA builds — sideload `.via-v3.json` in the Design tab)
- **Definitions**: MTKB60BLE ([vial.json](../firmware/mtkb60ble/stm32/vial/mtkb60ble.vial.json) · [via-v3.json](../firmware/mtkb60ble/stm32/via/mtkb60ble.via-v3.json)) · DK6064 ([vial.json](../firmware/dk6064/stm32/vial/dk6064.vial.json) · [via-v3.json](../firmware/dk6064/stm32/via/dk6064.via-v3.json))

### Tag Release Bundles & Hardware Note
- Pushing a new git tag triggers `.github/workflows/release.yml` (never overwrites an existing release body or existing assets) and builds 4 bundles per board (**Vial**, **VIA**, **Vial + Unifying**, **VIA + Unifying** — BLE always included). See [Release Bundles Guide](./releases.md) for variant comparison, zip contents, and SHA-256 verification.
- **GPIO / SWD reader requirement**: STM32 updates work over USB UF2, but **first-time nRF51 radio installation, full backups, and brick recovery require a 3.3 V GPIO / SWD reader/programmer** (`SWDIO`, `SWCLK`, `GND`). Any 3.3 V SWD-capable adapter works — you do **not** need Farpatch or a specific probe (e.g., ST-Link V2, DAPLink / CMSIS-DAP, J-Link, Raspberry Pi / SBC GPIO with OpenOCD, FT232H, RP2040, or Black Magic Probe).

## Open work

| # | Open item | Board | State |
| --- | --- | --- | --- |
| 1 | Radio stopped answering once after battery sleep; SWD attach restarted it (cause unknown) | DK6064 | Investigating |
| 2 | Cable-pull recovery and hung-image recovery during USB radio update | DK6064 | Host tests only |
| 3 | Full BLE, 2.4 GHz, and sleep validation with radio loader build | MTKB60BLE | Pending |
| 4 | Independent audit of custom BLE name and USB radio update | Both | Paused |
| 5 | Series current per power state and long-term battery validation | Both | Voltage logs only |
| 6 | Web configurator: "Unlock to save" requires a second click | Both | Upstream web app |
| 7 | Web configurator: macro save reports success while locked ([details](./mtkb60ble/web-config.md)) | Both | Upstream web app |
| 8 | Radio update from web configurator (currently CLI only via `kbdctl.py`) | Both | Planned |
| 9 | Plain `make` on MTKB60BLE nRF51 omits 2.4 GHz (`ENABLE_RF24=0` default); DK6064 enables it | MTKB60BLE | By config |
| 10 | Legacy unencrypted 2.4 GHz receiver (`RECEIVER=old`) | Both | Untested on hardware |

---

<details>
<summary>LLM Reference — Project Index & Status</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### Architecture & Layout
- Two `STM32F401RBT6` + `nRF51822` keyboards sharing core firmware in `firmware/common/{stm32,nrf51,rf24}/` with per-board units in `firmware/<board>/{stm32,nrf51}/`.
- Shared host tooling: `scripts/` (`kbdctl.py` + `kbd/`, `bin2uf2.py`, `stamp_image.py`, `gen_vial_def.py`, `radio_image.py`, `check_docs_sync.py`).
- Vendored headers: `firmware/third_party/` (CMSIS 5.9.0, ST device v2.6.9, TinyUSB 0.17.0, nrfx v2.0.0 MDK, S130 v2.0.1 API).
- Documentation contract: every guide in `docs/` has Human (top) + collapsed `LLM Reference` (bottom); every public C/Python symbol is documented in `docs/**/codebase/` (`scripts/check_docs_sync.py` enforced by `make test`).
- Rules & safety: `AGENTS.md`.

### MTKB60BLE Status
- **Silicon**: `STM32F401RBT6` + `"TNT-BT M V2"` (`nRF51822-QFAA`). Bootloaders: Plum UF2 `0.0.1` (`0xABCDF401`, `SP <= 0x2000FBF0`, magic `0xC220B134` @ `0x2000FC00`); nRF51 keeps MBR + `S130 v2.0.1` (`0x00000..0x1AFFF`), custom 4 KB loader at `0x1B000`, app at `0x1C000`.
- **USB**: `0x1915:0x520B`, Vial v6, VIA `0x0009`/`0x000D`, NV v5 (Sector 3, 12 x 1280 B slots).
- **Hardware-verified `[VERIFIED]`**: USB 1 kHz, Vial/VIA, NV persistence, BLE 3-host + Caps LED, `Space+U` Soft-Lock unlock, stock round trip, 2 h BLE soak, 2.4 GHz Unifying pairing + encrypted typing (~2,500 events), SWD `nrf51_full.hex` install preserving MBR/S130/bonds/UICR.
- **Battery**: Post-POR standby logs (`~3000 mAh` est. pack `[UNVERIFIED]`): Run 1 (`~4.89 d`) `4.001 -> 4.001 V` (`0.000 V`); Run 2 (`~8.99 d`) `4.000 -> 3.992 V` (`-0.00089 V/day`, well under `< 0.005 V/day`). Series current per state: `Unknown`.
- **Build quirk**: `config.mk` sets `RECEIVER` only; pass `ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1` on `make` for 2.4 GHz.

### DK6064 Status
- **Silicon**: `STM32F401RBT6` (`RDP0`) + Raytac `MDBT40-P` (`nRF51822-QFAA`, `RBPCONF` unlocked). Bootloader: TinyUF2 `0.8.0` (`0x57755A57`, `SP <= 0x2000FFF0`, magic `0xF01669EF` @ `0x2000FFFC`). **UART pins swapped vs MTKB60BLE: never cross-flash radio images.**
- **USB**: `0x45D4:0x0111`, Vial v6, VIA `0x0009`/`0x000D`, NV v5 (Sector 3).
- **Hardware-verified `[VERIFIED]`**: stock restore on both chips, USB typing, Vial/VIA + layout conversion, 1 kHz scan (~16,000 / 48,000 cycles per ms), BLE + custom name, 2.4 GHz typing (510 reports, 0 dropped), USB radio loader (10/10 updates, 10–14 s each, `PROTENSET0 = 0x0FFFFFFF`).
- **Battery**: Heavy daily use (`> 6 h/day`, `1400 mAh` pack): `3.992 -> 3.955 V` over `~4 d` (`-0.0093 V/day`, `[UNVERIFIED]` as current). Series current: `Unknown`.
- **Open issue**: Radio stopped responding once after battery deep sleep until SWD reset (`Unknown`; deep sleep is primary suspect `Inference`).

### LLM Reference Map
| File | Dense Reference Contents |
| --- | --- |
| [platform.md](./platform.md) | Shared silicon, UART frames, board delta table, shared code, low-power levers, host OS notes |
| [vial.md](./vial.md) | Vial v5/v6 keycodes, startup sequence, macOS HID usages, `vial-gui` & `usevia.app` / VIA 13 |
| [releases.md](./releases.md) | Tag release CI contract, 4-variant zip matrix per board, file roles, SHA-256 check |
| [codebase/README.md](./codebase/README.md) | Codebase doc index, `check_docs_sync.py` enforcement rules |
| [mtkb60ble/hardware.md](./mtkb60ble/hardware.md) | Pinout, clocks, Plum memory map, SWD headers, electrical limits |
| [mtkb60ble/firmware.md](./mtkb60ble/firmware.md) | Module layers, scan/debounce/USB budgets, CRC/fault/NV guards |
| [mtkb60ble/flashing.md](./mtkb60ble/flashing.md) | Build flags, UF2/USB/SWD flash addresses, rollback contracts |
| [mtkb60ble/battery.md](./mtkb60ble/battery.md) | 6-state / 5-tier FSM, `EXTI10`, nRF51 sleep fixes, voltage logs, 1000 mAh model |
| [mtkb60ble/web-config.md](./mtkb60ble/web-config.md) | USB descriptors, WebHID handshake, VIA/Vial/vendor `0xFD`, `USART1` frames |
| [mtkb60ble/rf24-protocol.md](./mtkb60ble/rf24-protocol.md) | Unifying & legacy ESB registers, frames, pairing FSM, AES-128-ECB `0xD3`, flash map |
| [mtkb60ble/nrf51-flash-rollback.md](./mtkb60ble/nrf51-flash-rollback.md) | nRF51 SWD flash/verify/rollback addresses, OpenOCD invariants, abort rules |
| [mtkb60ble/hardware-debug-log.md](./mtkb60ble/hardware-debug-log.md) | Hardware failure modes, verified root causes, voltage/current measurement protocol |
| [mtkb60ble/codebase/README.md](./mtkb60ble/codebase/README.md) | MTKB60BLE symbol/file registry |
| [dk6064/hardware.md](./dk6064/hardware.md) | Chips, rear-view orientation, pinout, `MDBT40-P` netmap, 7-pin tap, debug headers, memory map |
| [dk6064/swd-bringup.md](./dk6064/swd-bringup.md) | SWD probe wiring, hot-attach, STM32/nRF51 register addresses, RDP/RBPCONF rules |
| [dk6064/firmware.md](./dk6064/firmware.md) | Board deltas vs MTKB60BLE, `WK_PIN` pulse mode, radio parameters |
| [dk6064/flashing.md](./dk6064/flashing.md) | TinyUF2 / USB radio / SWD commands, macOS/Linux quirks |
| [dk6064/battery.md](./dk6064/battery.md) | Stock power bugs, 1000 mAh model, voltage logs, optimization backlog |
| [dk6064/protocols.md](./dk6064/protocols.md) | USB/Vial/VIA/UART contracts, stock keymap & layout-option packing |
| [dk6064/legacy-firmware.md](./dk6064/legacy-firmware.md) | Archived `1.0.3_cfw` design reference |
| [dk6064/codebase/README.md](./dk6064/codebase/README.md) | DK6064 symbol/file registry |

### Non-Negotiable Safety Invariants
- Never UART-DFU an nRF51 (`0x0E`, `0x7E05` permanently banned); only the loader at `0x1B000` updates the radio app over USB.
- Never mass-erase nRF51 (`ERASEALL`) or touch `0x00000..0x1AFFF` (MBR + S130) or UICR; SWD erase app region only with verified backup.
- Never enable LSE (`PC14` is matrix `c1` on MTKB60BLE, VBUS on DK6064); always use LSI.
- Never regress STM32 RDP 1 -> 0; never write `0x08000000..0x0800BFFF` (bootloader).
- 3.6 V max on both chips; never connect probe `3V3` while USB-C or battery is attached; power-cycle battery 5 s after SWD before sleep/power tests.
- Vial `customKeycodes` order is append-only (`USER05`/`0x7E05` = no-op). Zero inline comments in project code.

</details>
