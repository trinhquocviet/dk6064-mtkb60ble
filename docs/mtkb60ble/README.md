# MTKB60BLE

60 % wireless mechanical keyboard PCB (`STM32F401RBT6` + `nRF51822-QFAA` on a "TNT-BT M V2" sub-board) running the custom low-power firmware from [`firmware/mtkb60ble/`](../../firmware/mtkb60ble/).

| Guide | Contents |
| --- | --- |
| [User guide](./user-guide.md) | Keymap, connection modes, LEDs, low-battery warning |
| [Using VIA (usevia.app)](./usevia.md) | Switching Vial / VIA mode and sideloading the V3 definition |
| [Build, flash & rollback](./flashing.md) | Backup, build, bootloader, stock restore, safety nets |
| [Hardware](./hardware.md) | Pinout, flash map, bootloader, UART protocol |
| [Firmware design](./firmware.md) | Source layout and design decisions |
| [CLI](../../scripts/mtkb60ble/README.md) | `mtkb60ble_cli.py` and the stock backup tool |
| [Battery life](./battery.md) | 1800 mAh estimates and how to measure |
| [Verification status](./verification.md) | What is proven on hardware and what is open |
| [Changelog](./changelog.md) | Versions |

Status: flashed and running on hardware (2026-11-28). USB typing, Vial, LEDs, Soft-Lock and CLI flashing are verified; battery-powered Bluetooth tests are still open.

> [!WARNING]
> Only flash images built for this board. Never press `Fn + Left Shift` (`RADIO_DFU`) on **stock** firmware. Keep a restorable stock image ready before flashing ([how](./flashing.md#back-up-the-stock-firmware-first)).

Design principles, safety rules and host notes shared by all boards: [platform](../platform.md).
