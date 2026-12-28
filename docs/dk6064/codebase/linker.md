# `firmware/dk6064/stm32/ld/stm32f401rb_tinyuf2.ld`

## Purpose
Places the firmware in STM32F401RBT6 Sector 4 (`0x08010000..0x0801FFFF`, 64 KB), above TinyUF2 and the Sector 3 NV store, and keeps the TinyUF2 RAM magic word (`0x2000FFFC`) outside the stack.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `FLASH` | Memory (`rx`) | `ORIGIN = 0x08010000`, `LENGTH = 64K` |
| `RAM` | Memory (`rwx`) | `ORIGIN = 0x20000000`, `LENGTH = 65520` (ends at `0x2000FFF0`) |
| `_estack` | Linker symbol | `0x2000FFF0` initial MSP ceiling |
| `_sidata`, `_sdata`, `_edata`, `_sbss`, `_ebss`, `_end` | Linker symbols | Same roles as MTKB60BLE ([linker.md](../../mtkb60ble/codebase/linker.md)) |

## Public Functions
None (linker script).
