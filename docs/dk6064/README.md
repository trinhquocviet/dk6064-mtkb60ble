# DK6064

60/64% wired and wireless mechanical keyboard (`STM32F401RBT6` + Raytac `MDBT40-P` `nRF51822-QFAA`) running shared custom firmware (`firmware/dk6064/` + `firmware/common/`).

**Status**: USB 1000 Hz, Vial/VIA, BLE (3 hosts, custom name), Logitech-Unifying-compatible 2.4 GHz, and USB radio updates work on hardware. Battery life and sleep soak testing are still in progress ([open work](../README.md#open-work)).

| Guide | Contents |
| --- | --- |
| [Hardware](./hardware.md) | Specs, PCB orientation, pinout, `MDBT40-P` traces, 7-pin tap, debug headers, flash map |
| [SWD bring-up & extraction](./swd-bringup.md) | SWD wiring matrix, hot-attach workflow, STM32 / nRF51 register reads, protection rules |
| [Firmware design](./firmware.md) | Architecture, deltas vs MTKB60BLE, `WK_PIN` pulse mode, radio settings |
| [Build, flash & recovery](./flashing.md) | Build commands, TinyUF2 flashing, USB radio updates, rollback |
| [Battery & power](./battery.md) | Stock power bugs, real voltage logs, ~1000 mAh runtime estimates, optimization backlog |
| [Protocols](./protocols.md) | USB identity, Vial/VIA, vendor `0xFD`, UART frames, stock default keymap |
| [Codebase docs](./codebase/README.md) | Per-module reference for DK6064 STM32 & nRF51 |
| [Legacy firmware](./legacy-firmware.md) | Archived `1.0.3_cfw` design reference (`main` commit `b66f16e`) |
| [Stock firmware](../../legacy/dk6064/README.md) | Vendor image and restore instructions |

Shared architecture, safety rules, and host OS notes: [platform.md](../platform.md).

---

<details>
<summary>LLM Reference — DK6064 Board Summary</summary>

- **Board ID**: `2` (`BOARD_ID = 2U`). Shared code: `firmware/common/{stm32,nrf51,rf24}/`; board overrides: `firmware/dk6064/{stm32,nrf51}/`.
- **STM32**: `STM32F401RBT6` (`RDP0`), TinyUF2 `0.8.0` (`0x57755A57`, drive `BLADEFLY`, `CURRENT.UF2` reads zeros), app `0x08010000` (`<= 64 KB`, Sector 4), `_estack <= 0x2000FFF0`, RAM magic `0xF01669EF` @ `0x2000FFFC`, NV `"DK62"` v5 in Sector 3 (`12 x 1280 B`).
- **nRF51**: Raytac `MDBT40-P` (`U3`, `nRF51822-QFAA`, `RBPCONF` unlocked), MBR + `S130 v2.0.1` (`0x00000..0x1AFFF` preserved), loader `0x1B000`, app `0x1C000`. **UART swapped vs MTKB60BLE**: `PIN_UART_TX = P0.11`, `PIN_UART_RX = P0.09` (never cross-flash). `BOARD_WK_PULSE = 1`, `BOARD_NRF_LED = 0`, `ENABLE_RF24 = 1` default.
- **USB / Configurator**: `0x45D4:0x0111`, Vial v6, VIA `0x0009`/`0x000D`, unlock `(0,0)+(2,13)`.

</details>
