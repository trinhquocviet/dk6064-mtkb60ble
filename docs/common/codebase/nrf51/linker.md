# `firmware/common/nrf51/ld/nrf51822_s130_v2.ld`

## Purpose
Linker script placing the custom `nRF51822-QFAA` application above `MBR + S130 v2.0.1` and the 4 KB radio loader (`0x1B000`, [loader.md](./loader.md)), while reserving `0x3BC00` for the image record and `0x3C000..0x3FFFF` for NV bond storage and placing application SRAM/stack inside `0x20002080..0x20003FFF` (above the S130 required `app_ram_base = 0x20002078`).

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `FLASH` | Memory (`rx`) | `ORIGIN = 0x0001C000`, `LENGTH = 0x1FC00` (`127 KB`, `0x1C000..0x3BBFF`) |
| `RAM` | Memory (`rwx`) | `ORIGIN = 0x20002080`, `LENGTH = 0x1F80` (`8,064 B`, `0x20002080..0x20003FFF`) |
| `_estack` | Linker symbol | `0x20004000` (`ORIGIN(RAM) + LENGTH(RAM)`) initial MSP |
| `_sidata`, `_sdata`, `_edata` | Linker symbols | Flash LMA and RAM VMA bounds for `.data` copy in `Reset_Handler()` |
| `_sbss`, `_ebss`, `_end` | Linker symbols | Zero-initialized `.bss` bounds |

## Public Functions
None (linker script).

## Hardware Registers & Notes
- `KEEP(*(.isr_vector))` preserves the 48-entry Cortex-M0 vector table under `-flto` and `--gc-sections`.
- `app_ram_base = 0x20002080` (`APP_RAM_BASE_ADDR`) is verified at runtime against `sd_ble_enable()`; S130 v2.0.1 returned `NRF_ERROR_NO_MEM` (4) for `0x20002000` and requires `0x20002078` on hardware (`AUD-139`).
- `make -C firmware/mtkb60ble/nrf51 ram-base-check` (prerequisite of `all` and `test`) fails when the `ORIGIN(RAM)` value here differs from `APP_RAM_BASE_ADDR` in `src/nrf51_common.h`.
