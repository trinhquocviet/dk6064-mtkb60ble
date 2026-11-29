# DK6064 & MTKB60BLE Firmware Workspace

Custom ultra-low-power firmware, hardware documentation, and host tools for the **DK6064** and **MTKB60BLE** wireless mechanical keyboards (`STM32F401RBT6` + `nRF51822`).

- **Docs**: [docs/README.md](docs/README.md) — [shared platform](docs/platform.md), [DK6064](docs/dk6064/README.md), [MTKB60BLE](docs/mtkb60ble/README.md).
- **Agent knowledge base**: [llm-docs/index.md](llm-docs/index.md).

## Current versions

| Board | Current version | Size | Status | Changes |
| --- | --- | --- | --- | --- |
| DK6064 | **1.0.3_cfw** | — | Built & host-tested (0.4.0_cfw running on hardware) | [changelog](docs/dk6064/changelog.md) |
| MTKB60BLE | **1.0.3_cfw** | — | Built & host-tested (0.9.0_cfw running on hardware) | [changelog](docs/mtkb60ble/changelog.md) |

Each board is versioned on its own: a new version of one does not change the other. `cfw` marks custom firmware, not a vendor release. Pushing a version tag (e.g. `v1.0.3`, `1.0.3_cfw`, `dk6064-1.0.3_cfw`, or `mtkb60ble-1.0.3_cfw`) automatically builds `.uf2` images with the tag version and publishes them alongside the VIA V3 and Vial JSON files to **GitHub Releases**.

> [!TIP]
> **Recommended configurator:** Use [**kb-config.viettr.work**](https://kb-config.viettr.work) in Chrome/Edge to remap keys, switch physical layout options, and manage device settings over WebHID. Standard Vial (`vial.rocks` / Vial desktop) and `usevia.app` (VIA V3) are also supported.

> [!WARNING]
> **Going back to the stock firmware is not guaranteed.** The round trip (custom → stock → custom) has **never been tested** on either keyboard.
>
> - Your keymap and settings are lost. Both firmwares use the same flash sector for settings.
> - **DK6064:** the bootloader cannot read the installed firmware back, so you cannot back up what shipped on your unit. A vendor `.uf2` may not be identical to it.
> - **MTKB60BLE:** dump and repack the stock firmware **before** the first flash ([how](docs/mtkb60ble/flashing.md#back-up-the-stock-firmware-first)). The raw dump cannot be copied back as it is. The stock keymap has to be entered again by hand.
> - Keep your own copies of the stock images somewhere safe. This repository does not include or distribute vendor firmware.
>
> Flashing is at your own risk and may void your warranty.

## Quick start (DK6064)

```bash
make -C firmware/dk6064 clean all test      # build dk6064.uf2 + run host tests
# hold ESC while plugging in USB -> drive BLADEFLY appears
cp firmware/dk6064/build/dk6064.uf2 /Volumes/BLADEFLY/   # macOS (Linux: dk6064_cli.py flash)
python3 scripts/dk6064/dk6064_cli.py info          # macOS needs: pip3 install hidapi
```

Estimated battery life on 1000 mAh: ~4 months typical use vs ~8 days with stock firmware ([details](docs/dk6064/battery.md)).

## Quick start (MTKB60BLE)

```bash
make -C firmware/mtkb60ble clean all test    # build mtkb60ble.uf2 + run host tests
```

Back up the stock firmware before the first flash: [build, flash & rollback](docs/mtkb60ble/flashing.md).

## Layout

| Path | DK6064 | MTKB60BLE | Shared |
| --- | --- | --- | --- |
| `firmware/` | `dk6064/` | `mtkb60ble/` | `third_party/` (CMSIS, TinyUSB) |
| `scripts/` | `dk6064/dk6064_cli.py` | `mtkb60ble/mtkb60ble_cli.py`, `mtkb60ble_backup.py` | `bin2uf2.py`, `gen_vial_def.py` |
| `docs/` | `dk6064/` | `mtkb60ble/` | `README.md`, `platform.md` |
| `llm-docs/` | `dk6064/` | `mtkb60ble/` | `index.md`, `platform.md`, `vial.md` |

## Safety rules

- `resources/` is read-only.
- Never overwrite the TinyUF2 bootloader (`0x08000000–0x0800BFFF`); `scripts/bin2uf2.py` enforces this.
- Never erase the `nRF51822` (stock radio firmware cannot be recovered).
- `temp/` and `tasks/` are git-ignored. Backups and private data stay there.

## Disclaimer

- This is an **unofficial, community project**. It is not affiliated with, sponsored by or endorsed by the keyboard, radio module or chip vendors. Product names, trademarks and USB identifiers belong to their owners and are used only to identify the hardware.
- Everything here is provided **"as is", without warranty of any kind** (see [LICENSE](LICENSE)).
- Flashing custom firmware can **brick the keyboard**, erase its settings and void its warranty. You do it **at your own risk**; the maintainer is not liable for any damage or data loss.
- Hardware facts were gathered from specific units. Your revision may differ: check the pinout, bootloader and **battery connector polarity** before flashing or connecting anything. Handle lithium batteries with care.
- Battery life figures are estimates, not measurements. Soft-Lock prevents accidental key presses; it is **not** a security feature.

## Maintainer

Viet Trinh — <viettrinh271291@gmail.com>

## License and notices

[MIT](LICENSE) © 2026 Viet Trinh. Vendored TinyUSB and CMSIS keep their own licenses, listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
