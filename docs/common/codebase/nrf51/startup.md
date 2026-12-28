# `firmware/common/nrf51/src/startup_nrf51822.c`

## Purpose
Bare-metal Cortex-M0 startup, 48-entry vector table (`g_pfnVectors`), SRAM bank retention enable (`RAMON`/`RAMONB`), `.data`/`.bss` initialization, and fail-safe `NVIC_SystemReset()` fault handlers (replacing stock `b .` infinite loop). Compiled with `-fno-lto`.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `g_pfnVectors[48]` | `const isr_fn_t[]` | `.isr_vector` section (`__attribute__((used))`) covering MSP, Cortex-M0 core exceptions, and nRF51 IRQs `0..31` |
| `WEAK_ALIAS` | Macro | Weak alias to `Default_Handler` for all overrideable exception/IRQ handlers |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `Reset_Handler` | `void -> void` | Disables IRQs (`__disable_irq`), enables all four 4 KB SRAM blocks via `NRF_POWER->RAMON` (`ONRAM0\|ONRAM1`) and `NRF_POWER->RAMONB` (`ONRAM2\|ONRAM3`) before `sd_softdevice_enable()`, copies `.data`, zeros `.bss`, executes `__DSB()/__ISB()`, re-enables interrupts via `__enable_irq()` (`PRIMASK=0` required before `sd_softdevice_enable()` `SVC`), calls `main()`, and resets via `NVIC_SystemReset()` if `main()` ever returns. |
| `HardFault_Handler` | `void -> void` | Calls `NVIC_SystemReset()` immediately instead of spinning in a `16 MHz` loop (suspected `RC-1` defense, `Inference`). |
| `Default_Handler` | `void -> void` | Calls `NVIC_SystemReset()` for any unhandled exception/IRQ. |

## Hardware Registers & Notes
- `NRF_POWER->RAMON` (`0x40000524`) and `NRF_POWER->RAMONB` (`0x40000554`) are written in `Reset_Handler()` prior to `sd_softdevice_enable()` while `POWER` is unprotected by S130 MPU.
- Never sets `NRF_MPU->DISABLEINDEBUG`.
