# `firmware/common/stm32/src/startup_stm32f401rb.c`

## Purpose
Minimal bare-metal Cortex-M4F startup, vector table (`g_pfnVectors`), PlumBootloader handover cleanup (`SystemInit`), `.data`/`.bss` initialization (`Reset_Handler`), and fault frame capture trampoline (`Default_Handler`). Compiled explicitly with `-fno-lto`.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `SystemCoreClock` | `uint32_t` | Global CMSIS clock variable initialized to `16000000UL` |
| `AHBPrescTable`, `APBPrescTable` | `const uint8_t[]` | Standard CMSIS prescaler lookup tables |
| `g_pfnVectors[101]` | `const isr_fn_t[]` | `.isr_vector` section (`__attribute__((used))`) with slots `7` (`0x1C`) & `8` (`0x20`) reserved `0` for CRC & length stamping |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `SystemInit` | `void -> void` | Disables IRQs (`CPSID I`), clears `SysTick`, clears `SCB->ICSR` pending flags, clears `NVIC->ICER/ICPR[0..2]`, pulses `RCC->AHB2RSTR_OTGFSRST` & disables `OTGFSEN`, sets `SCB->VTOR = 0x08010000`, enables FPU `CP10/CP11`. |
| `SystemCoreClockUpdate` | `void -> void` | CMSIS required no-op stub (clock updates performed in active `hal/clock.c`). |
| `Reset_Handler` | `void -> void` | Runs `SystemInit()`, copies `.data`, zeros `.bss`, calls `main()`. |
| `Default_Handler` | `__attribute__((naked)) void -> void` | Inspects `LR` bit 2 (`tst lr, #4`), passes `msp` or `psp` in `r0` to `fault_guard_handler_c()`. |

## Hardware Registers & Notes
- Compiled with `-fno-lto` alongside `KEEP(*(.isr_vector))` so weak ISR aliases and naked `Default_Handler` survive `-flto` and `--gc-sections`.
- `OTG_FS` reset clears residual CherryUSB state inherited when PlumBootloader jumps straight to application flash.
