# Third-Party Notices

The [GNU General Public License v3.0](LICENSE) covers the original work in this repository. The items below keep their own terms. Keep these notices when redistributing source or binaries.

## Vendored software (`firmware/third_party/`)

| Component | Version | Location | Copyright | License |
| --- | --- | --- | --- | --- |
| Arm CMSIS-Core | `5.9.0` | `cmsis/` (`core_cm0.h`, `core_cm4.h`, `cmsis_*.h`, `mpu_armv7.h`) | Arm Limited | Apache-2.0, [text](firmware/third_party/cmsis/LICENSE-CMSIS.txt) |
| STM32F4 CMSIS device | `v2.6.9` | `cmsis/` (`stm32f4xx.h`, `stm32f401xc.h`, `system_stm32f4xx.h`) | STMicroelectronics | Apache-2.0, [text](firmware/third_party/cmsis/LICENSE-ST.md) |
| TinyUSB (subset) | `0.17.0` | `tinyusb/` | Ha Thach (tinyusb.org) and contributors | MIT, [text](firmware/third_party/tinyusb/LICENSE) |
| Nordic nrfx MDK headers | `v2.0.0` | `nrf51_s130/mdk/` | Nordic Semiconductor ASA | BSD-3-Clause, [text](firmware/third_party/nrf51_s130/mdk/LICENSE-nrfx) |
| Nordic S130 `v2.0.1` API headers | `2.0.1` | `nrf51_s130/s130/` | Nordic Semiconductor ASA | Nordic SoftDevice license, [text](firmware/third_party/nrf51_s130/s130/s130_nrf51_2.0.1_license-agreement.txt) |

The S130 SoftDevice binary itself is not included. The custom nRF51 app runs on top of the SoftDevice already present on the radio module.

## Design ideas and interoperability

- The power state machine, `Space+U` Soft-Lock, `EXTI10` multiplexing, wear-levelled settings sector and macOS shortcut usages follow design ideas from the `lotlab` dual-mode keyboard firmware projects (`lotlab-nrf52-keyboard`, `lotlab-lot60ble`, GPL-3.0). No `lotlab` code is included: all C and Python code was written from the specifications in `docs/`, and a similarity scan against those projects runs in `make test` when the reference copies are present.
- Wire constants are used only for interoperability: USB HID descriptors, VIA (`0x0009`, `0x000D`), Vial v6, QMK keycode ranges and settings IDs, the radio module UART framing (`0xFD..0xFF`), Plum UF2 bootloader constants (`0xABCDF401`, `0x2000FC00`), and the Logitech Unifying receiver protocol for 2.4 GHz.
- Standard algorithms and register definitions (CRC-32/MPEG-2, STM32F401 RM0368, nRF51 reference manual) are public vendor specifications.
- Keyboard layouts in `firmware/*/*/vial/*.json` are based on the definitions that came with each keyboard. No vendor firmware is distributed in this repository.
- Logitech and Unifying are trademarks of Logitech. This project is not made or endorsed by Logitech.
