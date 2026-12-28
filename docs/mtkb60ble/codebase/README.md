# Codebase Documentation Registry (`docs/mtkb60ble/codebase/`)

All project source files under `firmware/mtkb60ble/`, `firmware/common/`, `scripts/`, Makefiles, and linker scripts contain **zero inline comments** (`//`, `/* */`, or explanatory `#`), enforced automatically by `scripts/check_docs_sync.py` during `make test`.

## Architecture Layers

```mermaid
flowchart TD
  Main["src/main.c (boot + 1 kHz superloop)"] --> App["src/app/* (g_app context & orchestration)"]
  App --> Kbd["src/keyboard/* (matrix, keymap_*, led, power_save)"]
  App --> Proto["src/protocol/* (usb_descriptors, vial_hid, ble_bridge)"]
  Kbd --> HAL["src/hal/* (clock, gpio, rtc_lpm, adc_batt, flash_store, uart_ble, fault_guard, image_check, bootloader)"]
  Proto --> HAL
  HAL --> TP["firmware/third_party/{cmsis,tinyusb}"]
  Proto -.->|USART1 0xFD..0xFF| NRF["firmware/common/nrf51/ + mtkb60ble/nrf51/ + rf24/"]
```

## Module Registry

| Module / Area | Documentation Page |
| --- | --- |
| Linker Script (`stm32f401rb_plum_uf2.ld`) | [linker.md](./linker.md) |
| Board pins and limits (`board.h`, `keyboard/keymap_default.h`) | [board.md](./board.md) |
| Shared STM32 modules (`firmware/common/stm32/`) | [common README](../../common/codebase/README.md) |
| Startup & Vectors (`startup_stm32f401rb.c`) | [startup.md](../../common/codebase/stm32/startup.md) |
| Boot CRC-32/MPEG-2 Check (`hal/image_check.*`) | [hal_image_check.md](../../common/codebase/stm32/hal_image_check.md) |
| 3-Fault Guard (`hal/fault_guard.*`) | [hal_fault_guard.md](../../common/codebase/stm32/hal_fault_guard.md) |
| `bootmagic` & Bootloader (`hal/bootloader.*`) | [hal_bootloader.md](../../common/codebase/stm32/hal_bootloader.md) |
| Clocks & Power Scale 3 (`hal/clock.*`) | [hal_clock.md](../../common/codebase/stm32/hal_clock.md) |
| GPIO & Analog Sweep (`hal/gpio.*`) | [hal_gpio.md](../../common/codebase/stm32/hal_gpio.md) |
| LSI RTC & STOP Entry (`hal/rtc_lpm.*`) | [hal_rtc_lpm.md](../../common/codebase/stm32/hal_rtc_lpm.md) |
| Hybrid Coulomb & `VREFINT` Battery (`hal/adc_batt.*`) | [hal_adc_batt.md](../../common/codebase/stm32/hal_adc_batt.md) |
| Sector 3 NV v5 Storage (`hal/flash_store.*`) | [hal_flash_store.md](../../common/codebase/stm32/hal_flash_store.md) |
| BLE `USART1` & `PA15` Wake (`hal/uart_ble.*`) | [hal_uart_ble.md](../../common/codebase/stm32/hal_uart_ble.md) |
| 5x15 COL2ROW Matrix & Debounce (`keyboard/matrix.*`) | [kbd_matrix.md](../../common/codebase/stm32/kbd_matrix.md) |
| Non-Blocking Status LEDs (`keyboard/led.*`) | [kbd_led.md](../../common/codebase/stm32/kbd_led.md) |
| 5-Layer Keymap & Dynamic Engines (`keyboard/keymap*`) | [kbd_keymap.md](../../common/codebase/stm32/kbd_keymap.md) |
| 6-State / 5-Tier Power Manager (`keyboard/power_save.*`) | [kbd_power_save.md](../../common/codebase/stm32/kbd_power_save.md) |
| TinyUSB Composite HID & FIFO (`protocol/usb_descriptors.*`) | [proto_usb.md](../../common/codebase/stm32/proto_usb.md) |
| VIA, Vial v6 & Vendor `0xFD` HID (`protocol/vial_hid.*`) | [proto_vial_hid.md](../../common/codebase/stm32/proto_vial_hid.md) |
| BLE Radio Bridge & 32-Ev FIFO (`protocol/ble_bridge.*`) | [proto_ble_bridge.md](../../common/codebase/stm32/proto_ble_bridge.md) |
| Application Context & Orchestration (`app/*`) | [app.md](../../common/codebase/stm32/app.md) |
| Application Entry (`main.c`) | [main.md](../../common/codebase/stm32/main.md) |
| nRF51822 Shared BLE Radio (`firmware/common/nrf51/`) | [common nrf51 README](../../common/codebase/nrf51/README.md) |
| nRF51822 MTKB60BLE Board Unit & 2.4 GHz Core (`nrf51/`, `rf24/`) | [nrf51/README.md](./nrf51/README.md) |
| Host Build & Verification Scripts (`scripts/*.py`) | [scripts.md](../../codebase/scripts.md) |
| Host Keyboard CLI (`scripts/kbdctl.py`, `scripts/kbd/`) | [kbdctl.md](../../codebase/kbdctl.md) |

---

<details>
<summary>LLM Reference — Codebase Map (Zero-Comment Documentation Registry)</summary>

Status: **WP-00..WP-06 + WP-08 + WP-09 + WP-11..WP-15 `AUDITED_PASS`** (`AUD-001..191` `VERIFIED` 2026-12-14; remaining gates: hardware `HW-P1`/`HW-P7` and the 2.4G long-use test). 2.4G user guide: `docs/mtkb60ble/guide-2.4g.md`.

### Firmware Layout (`firmware/mtkb60ble/stm32/`)

Shared STM32 modules (`app`, `hal`, `keyboard`, `protocol`, `main.c`, startup, `tusb_config.h`) live in `firmware/common/stm32/`; see `docs/common/codebase/README.md`. Board-owned files stay here.

| Module Path | Docs Entry | Status | Responsibility & Key Symbols |
| --- | --- | --- | --- |
| `ld/stm32f401rb_plum_uf2.ld` | `docs/mtkb60ble/codebase/linker.md` | Active | Flash `0x08010000` (64 KB), `_estack=0x2000FBF0`, `KEEP(*(.isr_vector))` |
| `src/board.h` | `docs/mtkb60ble/codebase/board.md` | Active | Pin constants, matrix `5×15`, `BOARD_UNUSED_PINS`, `SPACE_COLS_MASK`, LEDs, RAM magic, `USB_VID`/`USB_PID` |
| `src/keyboard/keymap_default.h` | `docs/mtkb60ble/codebase/board.md` | Active | Default layer data `populate_default_layers()` (included by shared `flash_store.c`) |
| `src/hal/bootloader.c` | `docs/common/codebase/stm32/hal_bootloader.md` | Active | `0x2000FC00` PlumBootloader jump (`bootloader_jump_uf2()`, `bootloader_reset_app()`, `bootmagic_check()`) |
| `src/protocol/vial_def.h` | `docs/codebase/scripts.md` | Generated (gitignored) | XZ-compressed `vial.json` bytes (`vial_def_xz`, `VIAL_DEF_XZ_LEN`, `VIAL_UID_BYTES`) |
| `src/protocol/usb_id.h` | `docs/mtkb60ble/codebase/board.md` | Generated (gitignored) | `USB_VID_RELEASE`/`USB_PID_RELEASE` from `vial.json` |

### Radio Firmware Layout (`firmware/common/nrf51/` shared, `firmware/mtkb60ble/nrf51/` board)

| Module Path | Docs Entry | Status | Responsibility & Key Symbols |
| --- | --- | --- | --- |
| `firmware/common/nrf51/ld/nrf51822_s130_v2.ld` | `docs/common/codebase/nrf51/linker.md` | Active | App Flash `0x0001C000` (`127 KB`), RAM `0x20002080` (`8,064 B`, `_estack=0x20004000`) |
| `firmware/common/nrf51/src/startup_nrf51822.c` | `docs/common/codebase/nrf51/startup.md` | Active | Cortex-M0 vectors (`-fno-lto`), `RAMON`/`RAMONB`, `__enable_irq()`, `HardFault_Handler` -> reset |
| `firmware/mtkb60ble/nrf51/src/board_nrf51.h` | `docs/mtkb60ble/codebase/nrf51/board.md` | Active | `PIN_WK` (`P0.00`), `PIN_LED` (`P0.01`), `PIN_UART_TX` (`P0.09`), `PIN_UART_RX` (`P0.11`), `BOARD_NAME` (`MTKB60BLE`), `BOARD_MFG_NAME` |
| `firmware/common/nrf51/src/nrf51_common.h` | `docs/common/codebase/nrf51/common.md` | Active | S130 RAM base `0x20002080`, NV `0x3C000` (`4 x 1024 B`), `BOND_SLOTS=3`, UART `0xFD..0xFF` command constants, IRQ priorities |
| `firmware/common/nrf51/src/uart_proto.c/.h` | `docs/common/codebase/nrf51/uart_proto.md` | Active | `NRF_UART0` `115200 8N1`, strict `0xFD`-synced parser (`0x0E` ignored), `FD 01`/`02`/`03` encoders, `uart_proto_deinit()` |
| `firmware/common/nrf51/src/bond_store.c/.h` | `docs/common/codebase/nrf51/bond_store.md` | Active | 4-page wear-levelled CRC-32 3-slot BLE bond/LTK/SysAttr store (`0x3C000..0x3CFFF`) |
| `firmware/common/nrf51/src/ble_hid.c/.h` | `docs/common/codebase/nrf51/ble_hid.md` | Active | `S130 v2.0.1` RC LFCLK (`DCDCEN=0`), DIS/BAS/HIDS, encrypted `sys_attr`/`FD 02` gates, 3-host bonding |
| `firmware/common/nrf51/src/power_off.c/.h` | `docs/common/codebase/nrf51/power_off.md` | Active | `P0.00` `NOPULL` + `GPIOTE PORT` `SENSE=LOW`, `20 ms` debounce -> `sd_power_system_off()` |
| `firmware/common/nrf51/src/policy.c/.h` | `docs/common/codebase/nrf51/policy.md` | Active | 24-bit wrap tick arithmetic, adv/pairing/UART-idle/report-hold gates, `wake_sched_t` |
| `firmware/common/nrf51/src/report_fifo.c/.h` | `docs/common/codebase/nrf51/ble_hid.md` | Active | `64 x 8 B` keyboard FIFO + `3000 ms` reconnect hold (`report_hold_t`) |
| `firmware/common/nrf51/src/radio_image.h`, `radio_update.c/.h` | `docs/common/codebase/nrf51/radio_update.md` | Active | Image format, version report, entry into the loader |
| `firmware/common/nrf51/loader/*`, `ld/nrf51822_loader.ld` | `docs/common/codebase/nrf51/loader.md` | Active | 4 KB radio loader at `0x1B000` |
| `firmware/common/nrf51/src/main.c` | `docs/common/codebase/nrf51/main.md` | Active | Radio main loop (`sd_app_evt_wait()` / `__WFE()`) |

### 2.4 GHz Radio Core

Shared since 2026-12-16: `firmware/common/rf24/`, see `docs/common/codebase/README.md`.

### Host Scripts (`scripts/`)

| Script | Docs Entry | Status | Responsibility |
| --- | --- | --- | --- |
| `scripts/stamp_image.py` | `docs/codebase/scripts.md` | Active | Patch CRC-32/MPEG-2 (`0x1C`) and length (`0x20`) into firmware `.bin` |
| `scripts/bin2uf2.py` | `docs/codebase/scripts.md` | Active | Pack `.bin` -> `.uf2` (`0xABCDF401`, `0x08010000`, `--sp-max 0x2000FBF0`, `--sp-last`) |
| `scripts/radio_image.py` | `docs/codebase/scripts.md` | Active | Pack loader + radio app into `nrf51_full.hex` (SWD) and `nrf51_radio.upd` (USB) |
| `scripts/gen_vial_def.py` | `docs/codebase/scripts.md` | Active | Validate & XZ-compress `vial.json` -> `src/protocol/vial_def.h` + `usb_id.h` |
| `scripts/kbdctl.py`, `scripts/kbd/__init__.py`, `scripts/kbd/boards.py`, `scripts/kbd/transport.py`, `scripts/kbd/via.py`, `scripts/kbd/cfw2.py`, `scripts/kbd/cfw1.py`, `scripts/kbd/uf2.py`, `scripts/kbd/radio.py` | `docs/codebase/kbdctl.md` | Active | Shared host CLI for MTKB60BLE + DK6064 |
| `scripts/check_docs_sync.py` | `docs/codebase/scripts.md` | Active | CI-enforced zero-comment, symbol sync (`docs/<board>/codebase/` + `README.md`), canonical, privacy & similarity check |

</details>
