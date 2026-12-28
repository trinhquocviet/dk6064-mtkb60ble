# `firmware/mtkb60ble/stm32/ld/stm32f401rb_plum_uf2.ld`

## Purpose
Linker script anchoring the custom firmware inside STM32F401RBT6 Sector 4 (`0x08010000..0x0801FFFF`, 64 KB) while protecting PlumBootloader (`0x08000000..0x0800BFFF`), Sector 3 NV (`0x0800C000..0x0800FFFF`), Sector 5 (`0x08020000+`), and the PlumBootloader RAM magic region (`0x2000FBF0..0x2000FFFF`).

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `FLASH` | Memory (`rx`) | `ORIGIN = 0x08010000`, `LENGTH = 64K` (Sector 4 hard ceiling) |
| `RAM` | Memory (`rwx`) | `ORIGIN = 0x20000000`, `LENGTH = 64496` (ends at `0x2000FBF0`) |
| `_estack` | Linker symbol | `0x2000FBF0` initial MSP ceiling preserving `0x2000FC00` RAM magic |
| `_sidata`, `_sdata`, `_edata` | Linker symbols | Flash source and RAM bounds for `.data` copy on startup |
| `_sbss`, `_ebss`, `_end` | Linker symbols | RAM bounds zero-initialized during `Reset_Handler()` |

## Public Functions
None (linker script).

## Hardware Registers & Notes
- `KEEP(*(.isr_vector))` prevents `--gc-sections` or LTO from pruning `g_pfnVectors[]`.
- Crossing past `0x0801FFFF` fails at link time so PlumBootloader Sector 5 block-skip erase hazards cannot occur.
