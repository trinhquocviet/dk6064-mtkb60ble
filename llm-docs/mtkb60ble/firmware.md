# MTKB60BLE — Custom Firmware Reference (`firmware/mtkb60ble/`)

Status (`2026-11-29`): **`1.0.3_cfw` host-tested; `0.9.0_cfw` verified on hardware** (§6). Design decisions: §7.

## 1. Build / test
| Item | Value |
| --- | --- |
| Command | `make -C firmware/mtkb60ble clean all test` |
| Output | `build/mtkb60ble.uf2` (must stay `<= 64 KB` Sector 4), family `0xABCDF401`, base `0x08010000`, `SP=0x2000FBF0`, `bcdDevice=0x9103` (`1.0.3_cfw`), product `MTKB60BLE` (clean `iProduct`; version via `bcdDevice`, `0xFD 0x10`, VIA `0x02 0x04`) |
| Pack | `objcopy` -> `stamp_image.py <bin> --max-size 0x10000` (CRC-32/MPEG-2 @`0x1C`, len @`0x20`, bytes `0x1C..0x23` as 0) -> `bin2uf2.py <bin> <uf2> --family 0xABCDF401 --max-size 0x10000 --sp-max 0x2000FBF0` |
| Tests | `tests/test_vial_json.py` (header==JSON, UID, VID/PID, 18 customKeycodes order, `USER00..07` stock order, no `RADIO_DFU`, `lighting none`, `via/mtkb60ble.via-v3.json`, `version.h` sync, VIA 13 keycodes) + `scripts/test_via_probe.py` + `tests/test_image_stamp.py` + `tests/test_firmware.c <sample>` (11 tests incl. NV v1->v2 migration, `USER17 HOST_TOG`, VIA 13, `0xFD 0x10/0x11`, `0x0E` echo) |
| Gotchas | CLI/`make` needs `arm-none-eabi-gcc`; `adc_batt.c` needs `<stdbool.h>`; after changing shared scripts run every board's tests |

## 2. Modules
| File | Notes |
| --- | --- |
| `ld/stm32f401rb_plum_uf2.ld` | `FLASH 0x08010000 192K`, `RAM 64496`, `_estack=0x2000FBF0` |
| `src/startup_stm32f401rb.c` | `SystemInit`: `CPSID I`, SysTick off, `SCB->ICSR` `PENDSTCLR|PENDSVCLR`, `NVIC->ICER/ICPR[0..2]`, `OTG_FS` reset, `VTOR=0x08010000` |
| `src/main.c` | `gpio_clocks_init -> clock_init_hsi_16mhz -> bootmagic_check -> VBUS cfg -> gpio_set_unused_analog -> matrix/led/uart/rtc init -> __enable_irq() -> flash_store_load -> adc_batt_init+sample -> power_save_init` |
| `src/hal/rtc_lpm.c` | `rtc_lpm_row_mask_to_exti()` (r3->EXTI4, r4->EXTI5; host-testable). Light STOP: `exti10_route(true)` (PA10 falling, USART1 clocked) + inner loop of `2 s` RTC slices polling `PC10`; returns `USB/KEY/UART/RTC`, never returns per slice. Deep/Soft-Lock: `exti10_route(false)` (PC10 rising), USART1 + SysTick gated. Whole hardware body under `#ifndef HOST_TEST` |
| `src/hal/flash_store.c` | `mtkb60ble_nv_config_t` 772 B, `"MT60"` v2 (`host_mode` in former `reserved` byte, in-RAM v1->v2 migration, `static s_staged`). `load` read-only. `save`: lazy Sector 3 erase if foreign data or full |
| `src/hal/adc_batt.c` | **Low-battery only** (PB0 unusable): VREFINT burst (`TSVREFE`, avg4 ch17 @480 cycles) -> `calc_vdda_mv` -> `vdda_to_level(vdda, prev)`: `>=3250 mV` OK=100, `<3250` LOW=15, `<3100` CRIT=5, +40 mV hysteresis to recover; `apply_sample` needs 3 consecutive samples to drop (`drop_streak`/`low_streak`), recovers at once. `raw_adc`/`vbat_mv` = 0. `adc_batt_probe_hw()` = PB0-only diagnostic. Thresholds [UNVERIFIED] until a real discharge test |
| `src/hal/image_check.c` | `image_crc32_mpeg2` (nibble table) + `image_check_verify(0x08010000)`: `len==0 && crc==0` -> UNSTAMPED (SWD ELF ok); bad len (`<0x200`, `>0x10000`, `%4`) or CRC mismatch -> `main()` calls `bootloader_jump_uf2()` before any init |
| `src/hal/fault_guard.c` + `startup` naked `Default_Handler` | all faults/unexpected IRQs -> `BKP1R=0xFA17xxxx` consecutive count, `BKP2R=IPSR`, `BKP3R=stacked PC`, `BKP4R` total, reset; 3rd consecutive -> Plum magic + reset; `fault_guard_mark_healthy()` after 10 s uptime |
| `src/keyboard/led.c` | No `delay_ms`. `led_blink_pattern(count,on,off,now)` / `led_is_blinking()` drive `PIN_LED_PRIMARY`; `led_all_off()` does **not** cancel a running pattern (Soft-Lock pulse survives `leds_off`); `led_test_get_state()` under `HOST_TEST` |
| `src/keyboard/keymap.c` | `g_mtkb60ble_defaults` (`layout_options=0x0008`, `host_mode=0`); `UK_BATT_Q` -> `req_batt_query`; `UK_HOST_TOG` (`USER17`) -> `req_toggle_host`; `KC_MISSION_CTRL` (`0x00C1`) / `KC_LAUNCHPAD` (`0x00C2`); `QK_BOOT=0x7C00`; unsupported quantum codes (`> 0x00FF`) dropped |
| `src/keyboard/matrix.c` | `COL2ROW` scan: write LOW before output mode, 30 µs select settle, 20 µs post-release column recovery; 5 ms per-key debounce |
| `src/protocol/ble_bridge.c` | + `ble_bridge_send_battery(pct)` -> `FD 0D pct 00 FF` |
| `src/protocol/vial_hid.c` | Dual-mode VIA 13 / Vial 6 (`0x01`, `0x02 0x03/0x04/0x06`, `0x03 0x05`, `0x0E` echo); `0xFD 0x04` allowlist `{04,07,08,09,0A}`; `0xFD 0x08` battery; `0xFD 0x10` version; `0xFD 0x11` host_mode. `main.c` uses Shared HID `EP2 IN` pending-state pump + 8-slot Raw HID TX ring buffer + 30 ms deferred NV save |
| `src/hal/uart_ble.c` | `uart_ble_get_last_rx` preserves PRIMASK (no unconditional `__enable_irq`) |

## 3. `0xFD 0x08` GET_BATTERY (17 B)
`rx[2] != 0` => fresh ADC burst first. Reply: `[0]=0xFD [1]=0x08 [2]=0x00 [3]=pct [4..5]=raw_adc [6..7]=vbat_mv [8..9]=vdda_mv [10..11]=vref_raw [12..15]=sample_count [16]=last_ble_tx_pct`, `[17..31]=0`. `[2]=0xFF` if no battery view.

## 4. Default keymap (Vial protocol 6 codes, same as stock)
- `VIAL_PROTO_VERSION = 6` (`0xFE 0x00`) -> vial-gui uses `keycodes_v6`: `MT 0x2000`, `LT 0x4000`, `TO 0x5200+l`, `MO 0x5220+l`, `DF 0x5240+l`, `TG 0x5260+l`, `QK_BOOT 0x7C00`, `QK_CLEAR_EEPROM 0x7C03`, `USERnn = QK_KB 0x7E00+n` (see [../vial.md](../vial.md)).
- `USER00..07` = stock order: `BT_CH1 BT_CH2 BT_CH3 RF_24G BT_UNPAIR RSVD_05(stock RADIO_DFU, no-op) SOFT_LOCK(LOCK_KB) BATT_Q(RGB_BAT)`; appended `USER08..17`: `MODE_TOG BT_PAIR MAC_MCTL MAC_LPAD MAC_SPOT MAC_DICT MAC_DND MAC_LOCK MAC_SHOT HOST_TOG`.
- Defaults == live EEPROM dump `temp/mtkb60ble-backup/keymap_decoded.json` (L0/L1) except `L1(3,0)` `0x7E05 -> KC_TRANSPARENT` and `L1(1,4)` `T -> MODE_TOG 0x7E08` (host-diffed 2026-11-28).

## 5. Open items (hardware)
| Test | Pass criteria |
| --- | --- |
| Full matrix | no ghost/missing keys; Backspace column `(0,13)` vs `(0,14)` |
| BLE 1–3 / 2.4G on battery, unplug/replug | replug `<= 2.1 s` (Light STOP), `< 100 ms` (Deep Sleep / Soft-Lock) |
| Caps sync in Light STOP | LED follows host without key press |
| Light STOP + Deep Sleep | counters increase, `0` spurious wakes, first key not lost |
| Low-battery thresholds | real discharge: `vdda_mv` vs cell voltage |
| Lazy-erase rollback | boot without save -> stock restore keeps stock settings |
| `BT_PAIR` | behaviour on `TNT-BT M V2` |
| Current | all states measured |
- Pending idea: `bin2uf2.py` option to emit the SP word as the last UF2 block (interrupted copy stays in force-update mode).

## 6. Hardware results (2026-11-28)
- [VERIFIED] CLI flash via PlumBootloader; app boots (`1915:520B`, 48 MHz USB, VBUS `PC10`=1, `uptime_ms` advances, boot CRC passes, 0 faults); repeated CLI reflash works.
- [VERIFIED] USB typing; Vial proto 6 / UID `6cd9a65ae8a37a8c`, remap persists (NV slots 14 after lazy erase).
- [VERIFIED] LEDs: ESC=`PC11` (`PIN_LED_PRIMARY`), Caps=`PB8`, `PA8` no visible LED, LCTRL = nRF51822 LED (blinks while advertising, stock too).
- [VERIFIED] Soft-Lock + Space+U. nRF sleeps in USB mode and in deep sleep on battery.
- [VERIFIED] Battery: `PB0` ~0 V even with internal pull-up -> no divider (earlier floating readings were sampling artefacts); TP4056 charge status not wired. `BATT_Q` (`Fn+Z`): 1 long blink = OK, 5 fast = LOW/CRIT.
- [OPEN] Locking from MODE-BLE (cable plugged) leaves nRF advertising. Tried Soft-Lock = FORCE_USB transport + extra WK pulse + restore on unlock -> did not work on hardware, reverted. Root cause Unknown.
- Diagnostic CLI: `fault` (`0xFD 0x09`: `[3..6]` BKP1R, `[7..10]` IPSR, `[11..14]` PC, `[15..18]` total), `led-test` (`0xFD 0x0A`), `adc-probe` (`0xFD 0x0C`), `battery --probe {pu,pd}`.

## 7. Design decisions
| ID | Decision |
| --- | --- |
| D1 | `firmware/mtkb60ble/` self-contained; extract shared code only after verification |
| D2 | `EXTI10` time-multiplex: Light STOP = `PA10` UART wake + inner 2 s RTC `PC10` poll (no return per slice) + 200 ms post-Caps RX grace; Deep/Soft-Lock = `PC10` rising, USART1 gated |
| D3 | 3 LEDs; `PA7` (unpopulated RGB) -> analog; non-blocking blink, no `delay_ms` in `led.c` |
| D4 | Battery via `VREFINT` only (PB0 path removed); never inject `0x69`/`0x73` into BLE reports; `BT_PAIR` no-op until verified |
| D5 | Vial protocol 6, stock custom-key order, own UID `…8c` (distinct from stock `…8b`), `lighting none`, no `RADIO_DFU` |
| D6 | Defaults = stock keymap except `L1(3,0)` transparent and `L1(1,4)` `MODE_TOG`; `QK_BOOT` only on `Fn+/` |
| D7 | `bootmagic_check()` (`PA1` + `PC13`/`PC4`), post-bootloader cleanup + explicit `__enable_irq()`, lazy Sector 3 erase on first save |
| A/C/D | App <= 64 KB CRC-stamped; boot `image_check_verify()`; fault guard (3 faults -> bootloader) |

## 8. Return to stock
- `stock_app_restore.uf2` (local) == application region of the stock dump, byte for byte; 278 blocks, `0x08010000..0x08021600` [VERIFIED offline 2026-11-28].
- Custom FW writes only Sector 3 and its app lives in Sector 4; Sector 5 keeps the stock tail.
- UF2 cannot write Sector 3: stock keymap must be re-entered (backup JSON); no restore tool.
- **Round trip never tested on hardware.**
