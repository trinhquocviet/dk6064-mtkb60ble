# `firmware/common/stm32/src/hal/clock.c` & `clock.h`

## Purpose
Configures system clocks, permanent PWR VOS Scale 3 (`<= 60 MHz` per RM0368/DS9716), Flash wait states (`0 WS` at 16 MHz HSI, `1 WS` at 48 MHz PLL), 1 kHz `SysTick` monotonic `millis()`, low-power `__WFI()` delays, and APB2 UART baud updates across USB (`48 MHz`) and battery (`16 MHz`) transitions.

## Data Structures & Constants
None (stateless clock driver plus monotonic millisecond counter).

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `clock_init_hsi_16mhz` | `void -> void` | Calls `uart_ble_flush_tx()` before switching `RCC->CFGR` so pending UART frames drain at pre-switch BRR, enables HSI (200k-iter timeout guard), switches `SYSCLK` to 16 MHz HSI (`/1` AHB/APB1/APB2, bounded `SWS` wait), disables PLL/HSE/CSS, waits `PLLRDY == 0 && HSERDY == 0` with bounded timeout, configures `PH0`/`PH1` (`PIN_HSE_IN`/`PIN_HSE_OUT`) to `GPIO_MODE_ANALOG` (`GPIO_PULL_NONE`) to prevent floating digital input leakage when HSE is off, selects VOS Scale 3 (`PWR_CR_VOS_0` with `RCC->APB1ENR` and `PWR->CR` readbacks), sets `0 WS` Flash latency, configures `SysTick` to 1 kHz, and notifies `uart_ble_set_pclk(16000000UL)`. |
| `clock_enter_usb_48mhz` | `void -> bool` | Idempotent check; calls `uart_ble_flush_tx()` before any PLL/clock switch, ensures `PLLON`/`PLLRDY` are cleared via `clock_init_hsi_16mhz()`, restores `PH0`/`PH1` to `GPIO_MODE_IN` (`GPIO_PULL_NONE`) before starting 16 MHz HSE (200k-iter timeout fallback to HSI restoring `PH0`/`PH1` analog), configures PLL `PLLM=8, PLLN=96, PLLP=4, PLLQ=4` (`2 MHz` VCO_IN, `192 MHz` VCO) in permanent VOS Scale 3, sets `1 WS`, sets APB1 `/2` (`24 MHz`) and APB2 `/1` (`48 MHz`), switches `SWS` with bounded wait, updates `SystemCoreClock`, and calls `uart_ble_set_pclk(48000000UL)`. |
| `clock_enter_ble_16mhz` | `void -> void` | Clears `USB_OTG_FS->GCCFG`, gates `RCC->AHB2ENR_OTGFSEN`, and calls `clock_init_hsi_16mhz()`. |
| `clock_systick_enable` | `(bool enable) -> void` | Arms or stops `SysTick` across STOP mode transitions. |
| `clock_sysclk_mhz` | `void -> uint32_t` | Returns active `SYSCLK` frequency in MHz (`16` or `48`). |
| `clock_is_vos_scale3` | `void -> bool` | Returns `true` when `PWR->CR & PWR_CR_VOS_Msk` matches Scale 3 (`PWR_CR_VOS_0`). |
| `millis` | `void -> uint32_t` | Returns monotonic 1 kHz millisecond counter. |
| `clock_advance_millis` | `(uint32_t delta_ms) -> void` | Atomically advances `s_millis` (`PRIMASK`-preserving on target; advances mock timer in `HOST_TEST`) to compensate Flash XIP/DWT stalls. |
| `delay_ms` | `(uint32_t ms) -> void` | Sleeps via `__WFI()` until `ms` ticks elapse. |
| `delay_us` | `(uint32_t us) -> void` | Busy-waits by counting SysTick cycles (wrap-safe), so it does not depend on the compiler output. Measured at 48 MHz: 523 cycles for 10 us, 1,004 for 20 us. If SysTick is off it falls back to an instruction loop that waits about twice as long as asked. |
| `clock_deadline_due` | `(bool pending, uint32_t at_ms, uint32_t now_ms) -> bool` | Wrap-safe retry gate: `true` when no retry is pending, else `(int32_t)(now_ms - at_ms) >= 0`. Explicit `pending` flag avoids the `at_ms == 0` sentinel that stalled NV save/compaction after `2^31 ms` uptime (`AUD-100`). Shared by firmware and `HOST_TEST`. |
| `SysTick_Handler` | `void -> void` | Increments monotonic `s_millis`. |
| `clock_test_set_millis`, `clock_test_advance_ms`, `clock_test_set_usb_fail` | `HOST_TEST` helpers | Set/advance mock millisecond clock and inject HSE/PLL failure fallback on host tests. |

## Hardware Registers & Notes
- Touches `RCC->CR`, `RCC->CFGR`, `RCC->PLLCFGR`, `RCC->APB1ENR_PWREN` (read-back before `PWR->CR`), `RCC->AHB2ENR_OTGFSEN`, `PWR->CR_VOS`, `FLASH->ACR`, `SysTick`.
- Calls `uart_ble_set_pclk()` from `hal/uart_ble.h` directly on `16 MHz <-> 48 MHz` transitions and `gpio_cfg()` from `hal/gpio.h` for `PH0`/`PH1` oscillator pin analog gating.
