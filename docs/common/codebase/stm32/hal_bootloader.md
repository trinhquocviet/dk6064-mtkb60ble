# `firmware/<board>/stm32/src/hal/bootloader.c` & `firmware/common/stm32/src/hal/bootloader.h`

## Purpose
Handles deterministic entry into the board UF2 bootloader (Plum on MTKB60BLE, TinyUF2 on DK6064) via RAM magic (`0x2000FC00 = 0xC220B134`) and power-on bootmagic matrix key detection (`PA1` row `r0` vs `PC13` `c0` / `PC4` `c9`).

## Data Structures & Constants
Uses `BOOT_RAM_MAGIC_ADDR` and `BOOT_RAM_MAGIC_UF2` from `board.h`. MTKB60BLE: `0x2000FC00` / `0xC220B134` (Plum). DK6064: `0x2000FFFC` / `0xF01669EF` (TinyUF2), boot keys row `PA1` with `PB4` (`ESC`) or `PB10` (`9`) pulled up (`bootmagic_check()`).

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `bootloader_jump_uf2` | `void -> void` | Disables IRQs, writes `0xC220B134` to `0x2000FC00`, issues `__DSB()`, and calls `NVIC_SystemReset()`. |
| `bootloader_reset_app` | `void -> void` | Disables IRQs, `__DSB()`, `NVIC_SystemReset()` without the RAM magic, so the bootloader starts the app again (vendor command `0xFD 0xB1`). |
| `bootmagic_check` | `void -> void` | Drives `PA1` LOW for `30 us`, samples pull-up columns `PC13` (`c0`) and `PC4` (`c9`), restores GPIO mode/pull registers, and jumps to UF2 if either key is held LOW at power-on. |

## Hardware Registers & Notes
- Touches `RCC->AHB1ENR_GPIOAEN | GPIOCEN`, `GPIOA` (`PA1`), `GPIOC` (`PC13`, `PC4`), `0x2000FC00`.
- Runs before global GPIO/USB/BLE init so broken application state can always be recovered by holding top-left key on plug-in.
