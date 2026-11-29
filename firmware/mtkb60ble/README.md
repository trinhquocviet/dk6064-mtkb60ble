# MTKB60BLE firmware

Bare-metal `STM32F401RBT6` + TinyUSB + Vial (protocol 6) firmware for the MTKB60BLE. Flashed and running; [hardware verification](../../docs/mtkb60ble/verification.md) is in progress.

Keep a restorable stock image ready before flashing ([guide](../../docs/mtkb60ble/flashing.md)), and **never implement or send `RADIO_DFU` (`0x0E`)**.

## Build & test

```bash
make -C firmware/mtkb60ble clean all test   # -> build/mtkb60ble.uf2
```

Last verified result: `26,920 B` binary (CRC-stamped), `106` UF2 blocks, family `0xABCDF401`, base `0x08010000`, `SP=0x2000FBF0`; Vial JSON checks, image-stamp tests and 10 host unit tests pass.

## Layout

| Path | Purpose |
| --- | --- |
| `ld/stm32f401rb_plum_uf2.ld` | `FLASH 0x08010000 / 192K`, `RAM 64496 B`, `_estack = 0x2000FBF0` (keeps PlumBootloader magic `0x2000FC00` intact) |
| `src/board_mtkb60ble.h` | All verified pins, clocks, NV/bootloader constants, ADC/VREFINT constants, USB `1915:520B`, `PIN_LED_PRIMARY` alias |
| `src/startup_stm32f401rb.c` | `SystemInit()` quiesces PlumBootloader state (`CPSID I`, SysTick, `SCB->ICSR` pending clear, `NVIC->ICER/ICPR`, `OTG_FS` reset) then sets `VTOR` |
| `src/main.c` | Init order, **explicit `__enable_irq()`**, 60 s BLE battery refresh, `BATT_Q`, 200 ms post-Caps UART grace, deferred/immediate NV save |
| `src/hal/` | `gpio`, `clock`, `uart_ble`, `rtc_lpm` (EXTI10 mux), `flash_store` (lazy Sector 3 erase), `bootloader`, `adc_batt` (`VREFINT`), `image_check` (boot CRC self-check), `fault_guard` (fault -> reset, 3x -> bootloader) |
| `src/keyboard/` | `matrix`, `keymap` (Vial v6 defaults, same codes as stock), `led` (non-blocking blink), `power_save` |
| `src/protocol/` | `ble_bridge` (+ `FD 0D` battery), `vial_hid` (+ `0xFD 0x08`), `usb_descriptors`, generated `vial_def.h` |
| `vial/mtkb60ble.vial.json` | Vial definition source of truth (layouts from stock `ble60_vial.json`, 17 `customKeycodes`: `USER00..07` keep stock order `0x7E00..0x7E07`, slot 5 disabled; no `RADIO_DFU`) |
| `tests/` | `test_vial_json.py`, `test_image_stamp.py` (Python stamp + C cross-check sample), `test_firmware.c` (host unit tests) |

## Documentation

- [Design](../../docs/mtkb60ble/firmware.md), [hardware](../../docs/mtkb60ble/hardware.md), [build & flash](../../docs/mtkb60ble/flashing.md)
- Full module / API reference: [`llm-docs/mtkb60ble/firmware.md`](../../llm-docs/mtkb60ble/firmware.md)
