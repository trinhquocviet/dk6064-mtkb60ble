# `firmware/common/stm32/src/hal/fault_guard.c` & `fault_guard.h`

## Purpose
Persists HardFault and unhandled interrupt diagnostics in RTC backup registers (`BKP1R..BKP4R`) and triggers automatic PlumBootloader UF2 recovery after 3 consecutive boot crashes.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `FAULT_GUARD_MAGIC` | Constant | `0xFA170000UL` upper halfword tag in `BKP1R` |
| `FAULT_GUARD_MAX_CONSECUTIVE` | Constant | `3U` crashes before automatic UF2 recovery |
| `fault_guard_snapshot_t` | `struct` | `{ magic_consec, ipsr, pc, total_count }` readback for `0xFD 0x09` |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `fault_guard_handler_c` | `(const uint32_t *frame) -> void` | Enables `PWREN` and `PWR_CR_DBP`, increments consecutive count (`BKP1R`) and lifetime count (`BKP4R`), logs `IPSR` (`BKP2R`) and stacked `PC` (`frame[6]`, `BKP3R`), calls `bootloader_jump_uf2()` if consecutive `>= 3` else `NVIC_SystemReset()`. |
| `fault_guard_mark_healthy` | `void -> void` | Resets `BKP1R` consecutive counter to `FAULT_GUARD_MAGIC`, keeping `BKP4R`. Must only be called once monotonic `uptime_ms >= 10000U` (wired in `main.c` superloop once `hal/clock.c` is active). |
| `fault_guard_read` | `(fault_guard_snapshot_t *out) -> void` | Populates snapshot from `BKP1R..BKP4R`. |
| `fault_guard_test_reset`, `fault_guard_test_reset_calls`, `fault_guard_test_uf2_calls` | `HOST_TEST` helpers | Reset and inspect simulated `BKP1R..4R`, reset counter, and UF2 recovery counter on host tests. |

## Hardware Registers & Notes
- Touches `RCC->APB1ENR_PWREN`, `PWR->CR_DBP`, `RTC->BKP1R..BKP4R`.
