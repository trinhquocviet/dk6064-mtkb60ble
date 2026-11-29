# Third-Party Notices

The [MIT license](LICENSE) covers the original work in this repository. The items below keep their own terms. Keep these notices when redistributing source or binaries.

| Component | Location | Copyright | License |
| --- | --- | --- | --- |
| TinyUSB (subset) | `firmware/third_party/tinyusb/` | Ha Thach (tinyusb.org) and contributors | MIT, [text](firmware/third_party/tinyusb/LICENSE) |
| Arm CMSIS-Core headers | `firmware/third_party/cmsis/` (`core_cm4.h`, `cmsis_*.h`, `mpu_armv7.h`) | Arm Limited | Apache-2.0, [text](firmware/third_party/cmsis/LICENSE-Apache-2.0.txt) |
| STM32F4 CMSIS device headers | `firmware/third_party/cmsis/` (`stm32f4*.h`, `system_stm32f4xx.h`) | STMicroelectronics | Apache-2.0, [text](firmware/third_party/cmsis/LICENSE-STM32F4-device.md) |

## Interoperability data

- The keyboard layouts in `firmware/*/vial/*.json` are based on the definitions that came with each keyboard (vendor file or stock firmware).
- Protocol, pinout and memory-map notes in `docs/` and `llm-docs/` describe observed behaviour of the hardware for interoperability. No vendor firmware is included.
- Design ideas (power state machine, Soft-Lock, wear-levelled settings, some macOS usages) follow the `lotlab` keyboard firmware projects.
- Keycode and protocol numbers follow the QMK, VIA and Vial conventions.
