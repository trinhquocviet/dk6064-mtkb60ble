# DK6064 Codebase Documentation Registry (`docs/dk6064/codebase/`)

DK6064 STM32 code is the shared `firmware/common/stm32/` set plus the board files in `firmware/dk6064/stm32/`. Shared module pages live in [docs/common/codebase/](../../common/codebase/README.md). All code has zero comments (enforced by `scripts/check_docs_sync.py`).

## Module Registry

| Module / Area | Documentation Page |
| --- | --- |
| Linker Script (`stm32f401rb_tinyuf2.ld`) | [linker.md](./linker.md) |
| Board pins and limits (`board.h`, `keyboard/keymap_default.h`) | [board.md](./board.md) |
| Radio board header (`nrf51/src/board_nrf51.h`), build | [nrf51/board.md](./nrf51/board.md) |
| `WK_PIN` pulse and sleep frame | [nrf51/wk_pulse.md](./nrf51/wk_pulse.md) |
| Shared radio modules | [common nRF51](../../common/codebase/nrf51/README.md) |
| Shared STM32 modules | [common README](../../common/codebase/README.md) |

---

<details>
<summary>LLM Reference — DK6064 Codebase Map</summary>

### Firmware Layout (`firmware/dk6064/stm32/`)

`1.0.3_cfw` layout definition (NV v5), BLE device name and radio update included. USB strings are provisional. Open points: [open work](../../README.md#open-work).

| Module Path | Docs Entry | Status | Responsibility & Key Symbols |
| --- | --- | --- | --- |
| `ld/stm32f401rb_tinyuf2.ld` | `docs/dk6064/codebase/linker.md` | Active | Flash `0x08010000` (64 KB), `_estack=0x2000FFF0` |
| `src/board.h` | `docs/dk6064/codebase/board.md` | Active | Pins, limits, TinyUF2 magic `0xF01669EF` @ `0x2000FFFC`, `EXTI14` VBUS, `BOARD_WK_PULSE 1` |
| `src/keyboard/keymap_default.h` | `docs/dk6064/codebase/board.md` | Active | Stock default Layers 0–1 (`static const` table) + Layers 2–4 transparent (`populate_default_layers()`) |
| `vial/dk6064.vial.json` | `docs/dk6064/codebase/board.md` | Active | 5×15 DK6064 layout, 4 layout controls from `1.0.3_cfw`, `0x45D4:0x0111`, shared `USER00..18` |
| `src/hal/bootloader.c` | `docs/common/codebase/stm32/hal_bootloader.md` | Active | TinyUF2 jump, boot keys `PA1` + `PB4`/`PB10` |
| `src/protocol/vial_def.h` | `docs/codebase/scripts.md` | Generated (gitignored) | XZ-compressed Vial JSON |
| `src/protocol/usb_id.h` | `docs/dk6064/codebase/board.md` | Generated (gitignored) | `USB_VID_RELEASE`/`USB_PID_RELEASE` |
| `tests/test_board.c`, `tests/test_dk6064_artifacts.py` | `docs/dk6064/codebase/board.md` | Active | Host C/Python tests for DK6064 board, keymap, Vial JSON, UF2 packing, and app integration; `elf-check` verifies ELF/UF2 |
| `via/dk6064.via-v3.json` | `docs/dk6064/codebase/board.md` | Active | Generated VIA V3 definition for usevia.app |
| `Makefile` | `docs/dk6064/codebase/board.md` | Active | Ordered object list (LTO), `bin2uf2.py --board dk6064 --sp-last`, `gen_vial_def.py --board dk6064` |

### Radio Layout (`firmware/dk6064/nrf51/`)

Logitech 2.4 GHz + BLE behind the radio loader. Test results: [docs/README.md](../../README.md). First suspect for the few failed 2.4 GHz send passes is the receiver on a USB 3 dock (`Inference`). Shared code in `firmware/common/nrf51/`.

| Module Path | Docs Entry | Status | Responsibility |
| --- | --- | --- | --- |
| `src/board_nrf51.h` | `docs/dk6064/codebase/nrf51/board.md` | Active | TX 11, RX 9, WK 0, `BOARD_NRF_LED 0`, `BOARD_WK_PULSE 1`, name `DK6064` |
| `tests/` | `docs/dk6064/codebase/nrf51/board.md` | Active | Host tests for pulse sleep, sleep frame (`0x12`), and board BLE/RF24 integration (`test_dk6064_nrf51.c`) |
| `Makefile`, `config.mk` | `docs/dk6064/codebase/nrf51/board.md` | Active | Includes shared `radio.mk`; 2.4G on, `RECEIVER = logitech` |

</details>
