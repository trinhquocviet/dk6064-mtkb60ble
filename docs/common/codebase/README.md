# Shared Codebase Documentation Registry (`docs/common/codebase/`)

Code in `firmware/common/<unit>/` (shared by MTKB60BLE and DK6064) follows the same zero-comment rule as the board folders and is checked by `scripts/check_docs_sync.py`. Pages live in `docs/common/codebase/<unit>/` (`stm32/`, `nrf51/`). Board-specific facts stay in `docs/<board>/codebase/`.

## STM32 Module Registry (`firmware/common/stm32/`)

Standalone validation (`make -C firmware/common/stm32 clean all test`): cross-compiles all 30 shared STM32 objects (`arm-check` across level and pulse board configs), checks zero comments, and runs ASan/UBSan host tests (`test_common_stm32`, `test_common_stm32_pulse`) covering `app/*` (keymap actions including `QK_BOOT`/`QK_CLEAR_EEPROM`/`BT_CH1..3`/`PAIR`/`UNPAIR`/`BATT_Q`, raw HID idle/dispatch, NV dirty/flush/retry, USB 6KRO/NKRO/BLE report diffing, power-save ops and LED shutdown), `board_common.h`, and shared HAL/keyboard/protocol APIs.

| Module / Area | Documentation Page |
| --- | --- |
| Board contract and TinyUSB Config (`board_common.h`, `tusb_config.h`) | [board_contract.md](./stm32/board_contract.md) |
| Startup & Vectors (`startup_stm32f401rb.c`) | [startup.md](./stm32/startup.md) |
| Boot CRC-32/MPEG-2 Check (`hal/image_check.*`) | [hal_image_check.md](./stm32/hal_image_check.md) |
| 3-Fault Guard (`hal/fault_guard.*`) | [hal_fault_guard.md](./stm32/hal_fault_guard.md) |
| `bootmagic` & Bootloader (`hal/bootloader.h`; `.c` board-owned) | [hal_bootloader.md](./stm32/hal_bootloader.md) |
| Clocks & Power Scale 3 (`hal/clock.*`) | [hal_clock.md](./stm32/hal_clock.md) |
| GPIO & Analog Sweep (`hal/gpio.*`) | [hal_gpio.md](./stm32/hal_gpio.md) |
| LSI RTC & STOP Entry (`hal/rtc_lpm.*`) | [hal_rtc_lpm.md](./stm32/hal_rtc_lpm.md) |
| Hybrid Coulomb & `VREFINT` Battery (`hal/adc_batt.*`) | [hal_adc_batt.md](./stm32/hal_adc_batt.md) |
| Sector 3 NV v5 Storage (`hal/flash_store.*`) | [hal_flash_store.md](./stm32/hal_flash_store.md) |
| BLE `USART1` & `PA15` Wake (`hal/uart_ble.*`) | [hal_uart_ble.md](./stm32/hal_uart_ble.md) |
| 5x15 COL2ROW Matrix & Debounce (`keyboard/matrix.*`) | [kbd_matrix.md](./stm32/kbd_matrix.md) |
| Non-Blocking Status LEDs (`keyboard/led.*`) | [kbd_led.md](./stm32/kbd_led.md) |
| 5-Layer Keymap & Dynamic Engines (`keyboard/keymap*`) | [kbd_keymap.md](./stm32/kbd_keymap.md) |
| 6-State / 5-Tier Power Manager (`keyboard/power_save.*`) | [kbd_power_save.md](./stm32/kbd_power_save.md) |
| TinyUSB Composite HID & FIFO (`protocol/usb_descriptors.*`) | [proto_usb.md](./stm32/proto_usb.md) |
| VIA, Vial v6 & Vendor `0xFD` HID (`protocol/vial_hid.*`) | [proto_vial_hid.md](./stm32/proto_vial_hid.md) |
| BLE Radio Bridge & 32-Ev FIFO (`protocol/ble_bridge.*`) | [proto_ble_bridge.md](./stm32/proto_ble_bridge.md) |
| Radio Loader Link (`protocol/radio_link.*`) | [proto_radio_link.md](./stm32/proto_radio_link.md) |
| Application Context & Orchestration (`app/*`) | [app.md](./stm32/app.md) |
| Application Entry (`main.c`) | [main.md](./stm32/main.md) |

## nRF51 Module Registry (`firmware/common/nrf51/`)

Module pages, build rules and the power-down sequence: [nrf51/README.md](./nrf51/README.md).

## 2.4 GHz Module Registry (`firmware/common/rf24/`)

Receiver protocols, runner and bare-metal radio HAL, with its own `Makefile` and host tests: [rf24/rf24.md](./rf24/rf24.md).

---

<details>
<summary>LLM Reference — Shared Codebase Map</summary>

### Shared STM32 Layout (`firmware/common/stm32/`)

Boards: `firmware/mtkb60ble/stm32/`, `firmware/dk6064/stm32/`. Include order: `-I<board>/stm32/src -I../../common/stm32/src`. Shared files include the neutral `board.h`, supplied by each board. Board-owned STM32 files: `src/board.h`, `src/hal/bootloader.c`, `src/keyboard/keymap_default.h`, generated `src/protocol/{vial_def,usb_id}.h`, linker script, Vial JSON, Makefile (explicit ordered object list: LTO output depends on link order).

| Module Path | Docs Entry | Status | Responsibility & Key Symbols |
| --- | --- | --- | --- |
| `src/board_common.h` | `docs/common/codebase/stm32/board_contract.md` | Active | Pin packing macros, `VREFINT_CAL_ADDR`, `FW_VERSION_U32`, `USB_BCD_DEVICE`, Vial/VIA protocol words; the macro contract for each board `board.h` |
| `src/tusb_config.h` | `docs/common/codebase/stm32/board_contract.md` | Active | TinyUSB compile-time device config (`OPT_MCU_STM32F4`, `CFG_TUD_HID=2`, `CFG_TUD_VBUS_SENSE=0`) |
| `src/startup_stm32f401rb.c` | `docs/common/codebase/stm32/startup.md` | Active | `SystemInit()`, `Reset_Handler()`, `Default_Handler()` fault hook, `-fno-lto` |
| `src/hal/clock.c/.h` | `docs/common/codebase/stm32/hal_clock.md` | Active | 16 MHz HSI VOS3 battery clock (`PH0`/`PH1` analog when HSE off), 48 MHz HSE PLL USB clock, `millis()`, `clock_advance_millis()` |
| `src/hal/gpio.c/.h` | `docs/common/codebase/stm32/hal_gpio.md` | Active | GPIO init, atomic `BSRR`, Analog sweep for unused/sleep pins (`PA11/PA12`, `PD2`), `gpio_test_get_mode` |
| `src/hal/rtc_lpm.c/.h`  | `docs/common/codebase/stm32/hal_rtc_lpm.md` | Active | LSI RTC (`TIM5_CH4` `±5%` cal), `LPDS\|FPDS\|LPLVDS` STOP, `EXTI10` mux (MTKB60BLE) or own `EXTI14` (DK6064), `EXTI18` suspend wake (`rtc_lpm_set_usb_wkup_exti`) |
| `src/hal/adc_batt.c/.h` | `docs/common/codebase/stm32/hal_adc_batt.md` | Active | Hybrid RTC state-time coulomb counter + `VREFINT` LDO-dropout empty anchor, 3-sample streak, `+40 mV` hyst |
| `src/hal/uart_ble.c/.h` | `docs/common/codebase/stm32/hal_uart_ble.md` | Active | `USART1` 115200 8N1 (`BRR` `16/48 MHz`), `64 B` TX/RX rings, `PA15` `WK_PIN` sleep edge |
| `src/hal/flash_store.c/.h` | `docs/common/codebase/stm32/hal_flash_store.md` | Active | Sector 3 wear-levelled `"MT60"` v4 (`1280 B`, shared `CRC->DR` + `__REV`), O(1) slot count, `PSIZE=x8`, lazy load, compaction |
| `src/hal/image_check.c/.h` | `docs/common/codebase/stm32/hal_image_check.md` | Active | Boot canonical CRC-32/MPEG-2 via STM32 `CRC->DR` (`__REV(word)`), `hw_crc32_mpeg2_words()`, `image_check_verify()` |
| `src/hal/fault_guard.c/.h` | `docs/common/codebase/stm32/hal_fault_guard.md` | Active | `BKP1R..BKP4R` crash tracking, `fault_guard_handler_c()`, `fault_guard_mark_healthy()`, `fault_guard_read()` |
| `src/hal/bootloader.c/.h`  | `docs/common/codebase/stm32/hal_bootloader.md` | Active | Board-owned: Plum `0x2000FC00` / TinyUF2 `0x2000FFFC` RAM-magic jump (`bootloader_jump_uf2()`, `bootloader_reset_app()`, `bootmagic_check()`) |
| `src/keyboard/matrix.c/.h` | `docs/common/codebase/stm32/kbd_matrix.md` | Active | `COL2ROW` `5×15` scan, 30 µs settle, `50 µs` STOP row pull-down settle, per-key 5 ms eager/symmetric debounce |
| `src/keyboard/keymap.c/.h`, `keymap_{codes,report,taphold,tapdance,combo,override,macro}.c`, `keymap_internal.h` | `docs/common/codebase/stm32/kbd_keymap.md` | Active | `mtkb60ble_nv_config_t` evaluator, tap-hold/Permissive/Retro, Macros, Tap Dance, Combos, Key Overrides, Alt Repeat, 6KRO+`21 B` NKRO, `USER00..18`, `Space+U` |
| `src/keyboard/led.c/.h`  | `docs/common/codebase/stm32/kbd_led.md` | Active | Non-blocking `PC11`/`PB8` blink state machine, `LED_ACTIVE_INDICATION_MS` (`5000 ms`) |
| `src/keyboard/power_save.c/.h` | `docs/common/codebase/stm32/kbd_power_save.md` | Active | 6-state / 5-tier power manager (`S1..S7b`), `5 s` watchdog, `10 min` stuck-key `25 Hz` poll, `3 s` Soft-Lock unlock |
| `src/protocol/usb_descriptors.c/.h` | `docs/common/codebase/stm32/proto_usb.md` | Active | TinyUSB Shared HID (`1/2/3/4`) + `0xFF60/0x61` Raw HID, 8-slot + 4-slot FIFOs |
| `src/protocol/vial_hid.c/.h` | `docs/common/codebase/stm32/proto_vial_hid.md` | Active | VIA `0x0009`/`0x000D`, Vial v6 (RAM-only lock, 2 s hold / 60 s relock), QSIDs `1,2,7,8,21,22`, `0xFD` cmds (incl. `0xB1`) |
| `src/protocol/ble_bridge.c/.h` | `docs/common/codebase/stm32/proto_ble_bridge.md` | Active | `0xFD..0xFF` nRF51822 codec, strict framed RX (`FD 01`/`02`/`03`), `128 B` `32`-event FIFO, 2.4G `FD 05` request |
| `src/protocol/radio_link.c/.h` | `docs/common/codebase/stm32/proto_radio_link.md` | Active | USB to radio loader message link |
| `src/main.c` | `docs/common/codebase/stm32/main.md` | Active | Boot + 1 kHz superloop |
| `src/app/app.h`, `src/app/app_{ctx,power_ops,nv,output,hid,actions,radio}.c` | `docs/common/codebase/stm32/app.md` | Active | `app_ctx_t g_app`, `app_ps_ops`, NV scheduling, report dispatch, Raw HID, custom-key actions |

### Shared nRF51 Layout (`firmware/common/nrf51/`)

Build rules: `radio.mk` (shared: ordered object list, `RECEIVER` check, backend check). Board-owned files: `src/board_nrf51.h`, `config.mk`, a short `Makefile` that includes both, `tests/`.

| Module Path | Docs Entry | Status | Responsibility |
| --- | --- | --- | --- |
| `src/radio_image.h`, `src/radio_update.c/.h` | `docs/common/codebase/nrf51/radio_update.md` | Active | Image format and flash map, version report, entry into the loader |
| `loader/loader_core.c/.h`, `loader/loader_{main,startup}.c`, `ld/nrf51822_loader.ld` | `docs/common/codebase/nrf51/loader.md` | Active | 4 KB loader at `0x1B000`: radio update over the UART |
| `src/nrf51_common.h` | `docs/common/codebase/nrf51/common.md` | Active | RAM base, NV layout, UART command constants, IRQ priorities |
| `src/startup_nrf51822.c`, `src/main.c` | `docs/common/codebase/nrf51/{startup,main}.md` | Active | Vectors, main loop |
| `src/ble_hid.c/.h`, `src/report_fifo.c/.h` | `docs/common/codebase/nrf51/ble_hid.md` | Active | S130 BLE HID, security, report queue |
| `src/bond_store.c/.h` | `docs/common/codebase/nrf51/bond_store.md` | Active | 3-slot bond storage |
| `src/uart_proto.c/.h` | `docs/common/codebase/nrf51/uart_proto.md` | Active | UART framing, idle suspend |
| `src/power_off.c/.h` | `docs/common/codebase/nrf51/power_off.md` | Active | `WK_PIN`, RTC1 wake, System OFF |
| `src/policy.c/.h` | `docs/common/codebase/nrf51/policy.md` | Active | Pure timing and security rules |

### Shared 2.4 GHz Radio Core (`firmware/common/rf24/`)

| Module Path | Docs Entry | Status | Responsibility & Key Symbols |
| --- | --- | --- | --- |
| `src/rf24_types.c/.h`, `src/rf24_hal.h` | `docs/common/codebase/rf24/rf24.md` | Active | Error/receiver/log enums, `rf24_nv_state_t`, `rf24_hal_t`, `rf24_secure_zero`, `rf24_crc32` |
| `src/esb_link.c/.h` | `docs/common/codebase/rf24/rf24.md` | Active | Channel-table hopping, retry on `RF24_ERR_TX_NO_ACK`, ACK payload capture |
| `src/unifying.c/.h` | `docs/common/codebase/rf24/rf24.md` | Active | `RF24_UNIFYING_PROTOCOL_CONFIRMED` gate, 3-step pairing SM, AES-128-ECB `0xD3`, reconnect, keep-alive, `0x0E` LED ACK, `0xC3` media |
| `src/legacy.c/.h` | `docs/common/codebase/rf24/rf24.md` | Active | Fixed `C2:C2:C2:C2:C3` ESB framing (untested on hardware) |
| `src/rf24_core.c/.h` | `docs/common/codebase/rf24/rf24.md` | Active | Receiver selector, NV+radio rollback (`backend_ready`), `rf24_core_is_pairing`, `rf24_core_set_battery_pct` |
| `src/rf24_runner.c/.h` | `docs/common/codebase/rf24/rf24.md` | Active | 2.4G pacing, keep-alive scheduler, retry without burning counters (`AUD-187`) |
| `src/nrf51_hal.c/.h` | `docs/common/codebase/rf24/rf24.md` | Active | Cortex-M0 bare-metal `NRF_RADIO`, `NRF_ECB`, `NRF_RNG`, `NRF_RTC1`, `NRF_NVMC` (`0x3D000..0x3EFFF`) |

</details>
