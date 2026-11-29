# Shared Platform

Both keyboards in this repository use the same two-chip design.

```
 key matrix ──► STM32F401RBT6 ──USB──► host (wired)
                 │  UART + wake pin
                 ▼
               nRF51822 ──BLE / 2.4 GHz──► host (wireless)
```

| Chip | Role |
| --- | --- |
| `STM32F401RBT6` (Cortex-M4F, 64 KB RAM) | Matrix scan, keymap, USB HID, Vial, power management |
| `nRF51822` (Cortex-M0, BLE + 2.4 GHz) | Wireless HID, bonding, channels; runs the vendor's radio firmware |

The STM32 sends key reports to the radio over UART (`0xFD … 0xFF` frames, 115200 8N1) and controls its sleep with a wake pin. On both boards the radio firmware is kept as-is and only the STM32 firmware is replaced.

## Board comparison

The boards are **not** interchangeable. Never flash one board's image onto the other.

| Item | [DK6064](./dk6064/README.md) | [MTKB60BLE](./mtkb60ble/README.md) |
| --- | --- | --- |
| Radio module | Raytac MDBT40 | "TNT-BT M V2" sub-board (`nRF51822-QFAA`) |
| Bootloader | TinyUF2 0.8.0, drive `BLADEFLY` | Plum UF2 0.0.1, drive `STM32F4Plum` |
| UF2 family | `0x57755A57` | `0xABCDF401` |
| Bootloader RAM magic | `0xF01669EF` @ `0x2000FFFC` | `0xC220B134` @ `0x2000FC00` |
| Flash used | 128 KB part layout, app 64 KB | 256 KB seen by bootloader, app limited to 64 KB |
| Matrix rows | `PA1, PA2, PA3, PA5, PA4` | `PA1, PA2, PA3, PA4, PA5` |
| USB detect pin | `PC14` | `PC10` |
| Caps Lock LED | `PB5` | `PB8` |
| Battery measurement | Radio query only | No divider; MCU low-battery warning |
| Vial protocol | 5 | 6 |
| Stock firmware backup | Vendor `.uf2` file | Dumped from the board before flashing |

## Safety rules for both boards

- **Never erase or DFU the nRF51822.** Its vendor firmware cannot be restored.
- **Never regress STM32 read-out protection from level 1 to 0.** That mass-erases the whole flash, bootloader included.
- **Keep the bootloader** at `0x08000000–0x0800BFFF`.
- **Back up first.** Have a restorable stock image before any write.
- **Check battery polarity** before connecting a pack.

## Low-power principles

- Put the STM32 in STOP within milliseconds of the last key and wake on row EXTI lines.
- Run from the internal 16 MHz oscillator on battery with PLL, crystal and USB block off.
- Put unused pins in analog mode.
- Put the radio to sleep (wake pin) after a long idle period.

## Host notes

- **macOS**: a keyboard seen for the first time shows **"Allow accessory to connect?"**. No HID interface works until you accept. The CLIs need `hidapi` (`pip3 install hidapi`).
- **Linux**: the CLIs use `/dev/hidraw*`. Add a udev rule for the board's USB IDs to allow non-root access.

## Repository layout

```
firmware/
  third_party/        shared CMSIS + TinyUSB
  dk6064/             DK6064 firmware (src, tests, vial, ld, Makefile)
  mtkb60ble/          MTKB60BLE firmware (same layout)
scripts/
  bin2uf2.py          shared UF2 packer + safety checks
  gen_vial_def.py     shared Vial JSON -> header generator
  stamp_image.py      CRC stamp for the MTKB60BLE image
  dk6064/             DK6064 host CLI
  mtkb60ble/          MTKB60BLE host CLI and backup tool
docs/                 platform.md (shared), dk6064/, mtkb60ble/
llm-docs/             index.md, platform.md, vial.md (shared), dk6064/, mtkb60ble/
resources/            read-only reference material
temp/ tasks/          git-ignored: local backups, private data, task logs
```

Device backups, stock images, checksums, host details and measurement logs stay under `temp/` and are never committed.

Adding a board: create `firmware/<board>/`, `scripts/<board>/`, `docs/<board>/` and `llm-docs/<board>/` ([firmware conventions](../firmware/README.md)).
