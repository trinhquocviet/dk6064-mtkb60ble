# DK6064

Wired + wireless 60/64 % keyboard PCB (`STM32F401RBT6` + `nRF51822`) running the custom low-power firmware from [`firmware/dk6064/`](../../firmware/dk6064/).

| Guide | Contents |
| --- | --- |
| [User guide](./user-guide.md) | Fn shortcuts, Soft-Lock, macOS keys in Vial, layout options |
| [usevia.app guide](./usevia.md) | Switching host mode and sideloading the V3 definition in `usevia.app` |
| [Build, flash & recovery](./flashing.md) | Build/test, bootloader entry, flashing on macOS and Linux, rollback |
| [Hardware](./hardware.md) | Specs, pinout, flash map, LEDs, battery connector warning |
| [Firmware design](./firmware.md) | Source layout, power design, Soft-Lock internals, keycodes, settings storage |
| [CLI & protocol](./cli.md) | `dk6064_cli.py`, vendor HID commands, UART frames |
| [Battery life](./battery.md) | 1000 mAh estimates vs stock, measurement method, optimisation backlog |
| [Changelog](./changelog.md) | Versions and what was verified |

Design principles, safety rules and host notes shared by all boards: [platform](../platform.md).
