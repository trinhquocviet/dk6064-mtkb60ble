# `firmware/common/stm32/src/hal/rtc_lpm.c` & `rtc_lpm.h`

## Purpose
Manages LSI-driven RTC wakeup timing (`TIM5_CH4` internal remap calibration targeting `±5%` accuracy), ultra-low-power STOP mode entry (`LPDS | FPDS | LPLVDS`), STOP-exit `16 MHz` HSI + `SysTick` + `USART1` resynchronization, `RTC->DR`/`TR`/`SSR` multi-day elapsed STOP duration measurement, `EXTI10` multiplexing (`PC10` VBUS rising/falling vs optional `PA10` UART start-bit wake), masked Soft-Lock / stuck-row sub-second RTC polling, and `USB_SUSPENDED` STOP mode. **NEVER enables LSE (`PC14` is matrix column `c1`).**

## Board wiring (macros from `board.h`)
Shared code covers two VBUS wirings. MTKB60BLE (`BOARD_VBUS_EXTI_MUXED 1`): VBUS on `PC10` shares `EXTI10` with `PA10` UART RX, switched by `SYSCFG->EXTICR[2]` (`exti_vbus_route()`). DK6064 (`BOARD_VBUS_EXTI_MUXED 0`): VBUS on `PC14` uses its own `EXTI14` (`EXTICR[3]` = port C); `PA10` stays on `EXTI10` and is armed in the wake mask only when `use_pa10`.

| Macro | MTKB60BLE | DK6064 | Use |
| --- | --- | --- | --- |
| `BOARD_VBUS_EXTI_MUXED` | `1` | `0` | Selects route and pending-bit handling |
| `BOARD_IMR_VBUS_LINE` | `EXTI_IMR_MR10` | `EXTI_IMR_MR14` | VBUS wake bit in STOP masks |
| `BOARD_IMR_VBUS_UART_ALL` | `EXTI_IMR_MR10` | `EXTI_IMR_MR10 \| EXTI_IMR_MR14` | Bits cleared with `ALL_STOP_EXTI_MASK` |
| `BOARD_PR_VBUS_UART_ALL` | `EXTI_PR_PR10` | `EXTI_PR_PR10 \| EXTI_PR_PR14` | Pending bits read by `EXTI15_10_IRQHandler` |
| `BOARD_IMR_UART_LINE(armed)` | `0UL` | `armed ? EXTI_IMR_MR10 : 0UL` | UART RX wake bit added in the Light STOP loop |
| `BOARD_ROW_MASK_TO_EXTI(m)` | `(m & 0x1F) << 1` | rows 3 and 4 swapped (`PA5`, `PA4`) | `rtc_lpm_row_mask_to_exti()` |

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `WAKE_SRC_NONE`, `WAKE_SRC_KEY`, `WAKE_SRC_USB`, `WAKE_SRC_RTC`, `WAKE_SRC_UART` | Bitmasks (`0U`, `1U..8U`) | Return wake source flags from STOP modes |
| `LIGHT_STOP_VBUS_POLL_SEC` | `2U` | Slice interval for optional `PA10`-routed Light STOP polling of `PC10` |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `rtc_lpm_row_mask_to_exti` | `(uint8_t row_mask) -> uint32_t` | Maps rows `r0..r4` bitmask to `EXTI1..EXTI5` bitmask (`PA1..PA5`). |
| `rtc_lpm_calc_prediv_s` | `(uint32_t lsi_hz) -> uint16_t` | Computes rounded `((lsi_hz + 64) / 128) - 1` clamped `100..500` (fallback `249U` outside `17..47 kHz`). |
| `rtc_lpm_needs_bdrst` | `(uint32_t bdcr) -> bool` | Returns `true` when `RCC->BDCR` `RTCSEL` is non-zero and not LSI (`10`). |
| `rtc_lpm_calc_tim5_clk_hz` | `(uint32_t sysclk_hz, uint32_t ppre1_bits) -> uint32_t` | Computes RM0368 `TIM5` kernel clock (`sysclk_hz` when `PPRE1` `/1` or `/2`, else `×2` APB1 frequency). |
| `rtc_lpm_calc_lsi_from_capture` | `(tim_clk_hz, cap1, cap2, *lsi_out) -> bool` | Computes `(tim_clk_hz * 8) / (cap2 - cap1)` and validates `[17000..47000]` Hz. |
| `rtc_lpm_calc_stop_ms_reload` | `(uint32_t lsi_hz, uint16_t wakeup_ms) -> uint16_t` | Converts sub-second `RTCCLK/16` interval to `RTC->WUTR` reload clamped `[1..0xFFFF]`. |
| `rtc_lpm_path_a_next_remaining` | `(remaining, slice, wake_flags, arm_rtc, *done_rtc) -> uint32_t` | Decrements `remaining` only when `arm_rtc` and `WAKE_SRC_RTC` fired; prevents non-RTC wakes from shortening Deep Sleep timeout. |
| `rtc_lpm_calc_elapsed_ms` | `(dr0, tr0, ssr0, dr1, tr1, ssr1, prediv_s) -> uint32_t` | Decodes BCD `RTC->DR` + `RTC->TR` + down-counting `RTC->SSR` (supporting multi-day durations across months/leap years) and returns `0UL` on invalid BCD or non-monotonic reads. |
| `rtc_lpm_stop_masked_needs_rtc` | `(arm_rtc_wakeup, wakeup_sec, arm_uart_rx_wake) -> bool` | Pure helper computing whether `lpm_enter_stop_masked_vbus` requires RTC wakeup (`arm_uart_rx_wake \|\| (arm_rtc_wakeup && wakeup_sec > 0)`), shared with `HOST_TEST`. |
| `rtc_lpm_path_a_route_pa10` | `(bool rtc_armed) -> bool` | Pure helper returning `true` to route `EXTI10 -> PA10` in Path A only when RTC polling is armed; routes `EXTI10 -> PC10` otherwise so USB plug wakes cleanly with dead LSI. |
| `rtc_lpm_can_enter_stop` | `(bool need_rtc, bool rtc_armed, uint8_t row_mask) -> bool` | Returns `!need_rtc \|\| rtc_armed` (aborts timed STOP `false` whenever RTC wakeup is required and not armed, even with `row_mask != 0`, so `main.c` keeps running `rtc_lpm_poll_recovery()` instead of trapping indefinitely in `T1` without `MR22`; untimed STOP such as `T2` Deep Sleep or Soft-Lock remains permitted). |
| `rtc_lpm_precheck_pins` | `(vbus_expected_high, vbus_is_high, row_mask, masked_row_high) -> uint32_t` | Shared pre-sleep pin state check returning `WAKE_SRC_USB`, `WAKE_SRC_KEY`, or `WAKE_SRC_NONE` before entering STOP. |
| `rtc_lpm_init` | `void -> void` | Enables `PWR`/`SYSCFG` clocks, sets `PWR_CR_DBP`, runs `BDRST` preserving `RTC->BKP0R..BKP4R` if `RTCSEL != LSI`, clears `LSEON | LSEBYP`, verifies `LSIRDY` + readback of `RTCSEL == LSI` / `RTCEN`, configures EXTI/NVIC, and calibrates LSI via `TIM5_CH4`. |
| `rtc_lpm_calibrate_lsi` | `void -> uint32_t` | Derives internal `TIM5` clock from `SYSCLK`/`PPRE1`, captures 8-edge LSI periods (~`2 ms`) on `TIM5_CH4` (`TIM_OR_TI4_RMP_0`), writes 2-step `RTC->PRER`, and updates `s_lsi_hz` only after successful `PRER` write + readback verification (preserves prior `s_lsi_hz` otherwise). |
| `rtc_lpm_get_lsi_hz` | `void -> uint32_t` | Returns last valid calibrated LSI frequency in Hz (`32000` default). |
| `rtc_lpm_is_ready` | `void -> bool` | Returns `true` when LSI started and `RCC->BDCR` readback confirms LSI RTC clock active. |
| `rtc_lpm_poll_recovery` | `void -> bool` | Non-blocking, `10 s` rate-limited LSI/RTC recovery check with zero wait iterations so wake latency stays unaffected. |
| `rtc_lpm_get_last_elapsed_ms` | `void -> uint32_t` | Returns elapsed STOP time in milliseconds captured via `RTC->DR`/`TR`/`SSR` using live `RTC->PRER & 0x7FFF` (or slice fallback) for Coulomb integration. |
| `rtc_lpm_set_usb_wkup_exti` | `(bool enable) -> void` | Arms (`RTSR.TR18`, clears `PR18`, sets `IMR.MR18`) or disarms `EXTI18` across `PWR_STATE_USB_SUSPENDED` awake windows as well as STOP mode, preventing missed host resume signaling when awake. |
| `rtc_lpm_take_usb_wkup` | `void -> bool` | Atomically (saved `PRIMASK`) reads and clears the `WAKE_SRC_USB` bit latched by `OTG_FS_WKUP_IRQHandler`/`EXTI10`; `main.c` feeds it to `power_save_inputs_t.usb_resume_signal` so a host resume seen while awake in `PWR_STATE_USB_SUSPENDED` (PLL48 off) restores `48 MHz` (`AUD-093`). |
| `lpm_enter_stop_masked_vbus` | `(arm_rtc_wakeup, wakeup_sec, arm_uart_rx_wake, vbus_expected_high, row_mask, col_mask) -> uint32_t` | Requires caller `PRIMASK == 0`; flushes UART TX, prepares masked matrix pins, clears `EXTI->PR = 0x3EU` after settle (`prepare_stop_and_precheck()`), runs `rtc_lpm_precheck_pins()`, aborts safely when `need_rtc && !rtc_armed`, preserves caller `PRIMASK` around `__WFI()` in `LPDS | FPDS | LPLVDS` STOP (`S7b` routes `PC10` falling + `EXTI18`), calls `clock_init_hsi_16mhz()`, retries LSI recovery (rate-limited `10 s`) on wake if not ready, and updates `s_last_stop_elapsed_ms`. |
| `lpm_enter_stop_masked` | `(arm_rtc_wakeup, wakeup_sec, arm_uart_rx_wake, row_mask, col_mask) -> uint32_t` | Convenience wrapper calling `lpm_enter_stop_masked_vbus(..., false, row_mask, col_mask)`. |
| `lpm_enter_stop_ms_vbus` | `(wakeup_ms, vbus_expected_high, row_mask, col_mask) -> uint32_t` | Arms `RTCCLK/16` sub-second RTC wakeup (aborting safely if `!rtc_armed` so `40 ms` polls never trap without `MR22`) with `vbus_expected_high`-aware EXTI routing and STOP-exit HSI/elapsed sync. |
| `finalize_stop_exit` (static, target) | `(bool have_t0, uint32_t dr0, uint32_t tr0, uint32_t ssr0, uint32_t fallback_ms) -> void` | Runs after every STOP exit that entered STOP. Calls `uart_ble_request_wake()` first so the next UART TX sends the wake byte, then re-times the elapsed RTC interval. |
| `lpm_enter_stop_ms` | `(uint16_t wakeup_ms, uint8_t row_mask, uint16_t col_mask) -> uint32_t` | Convenience wrapper calling `lpm_enter_stop_ms_vbus(wakeup_ms, false, row_mask, col_mask)`. |
| `lpm_enter_usb_suspend_stop` | `void -> uint32_t` | Enters `LPDS | FPDS | LPLVDS` STOP armed on `EXTI1..5`, `EXTI18`, and `PC10` falling while preserving D+ pull-up, restoring `s_usb_wkup_exti_en` on `EXTI18`, restoring `16 MHz` HSI + `SysTick` + `USART1` pclk, and capturing elapsed STOP ms on exit. |
| `lpm_enter_stop` | `(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake) -> uint32_t` | Convenience wrapper calling `lpm_enter_stop_masked_vbus(..., false, 0x1FU, 0x7FFFU)`. |
| `EXTI1_IRQHandler`..`EXTI15_10_IRQHandler`, `RTC_WKUP_IRQHandler`, `OTG_FS_WKUP_IRQHandler` | ISRs | Clear `EXTI->PR` / `RTC_ISR_WUTF` flags and latch `s_wake_flags`. |
| `rtc_lpm_test_reset`, `rtc_lpm_test_set_wake_result`, `rtc_lpm_test_set_ready`, `rtc_lpm_test_set_elapsed_ms`, `rtc_lpm_test_set_precheck`, `rtc_lpm_test_last_clock_restored`, `rtc_lpm_test_get_stop_calls`, `rtc_lpm_test_get_last_params`, `rtc_lpm_test_get_last_vbus_high`, `rtc_lpm_test_usb_wkup_exti_enabled`, `rtc_lpm_test_set_usb_wkup` | `HOST_TEST` helpers | Inspect and inject STOP outcomes, precheck early returns, clock-restore tracking, `EXTI18` tracking, RTC readiness, elapsed durations, masks, `vbus_expected_high`, and timers using shared pure firmware decision helpers. |

## Hardware Registers & Notes
- Touches `PWR->CR`, `RCC->{BDCR,CSR,CFGR,APB1ENR,APB2ENR}`, `RTC->{WPR,ISR,PRER,CR,WUTR,TR,DR,SSR,BKP0R..BKP4R}`, `SYSCFG->EXTICR[0..2]`, `EXTI->{IMR,RTSR,FTSR,PR}`, `TIM5`, `SCB->SCR`, and `NVIC`.
- Callers MUST enter `lpm_enter_*` with `PRIMASK == 0` (interrupts enabled); the driver saves/restores `PRIMASK` cleanly around pre-WFI critical checks and returns `WAKE_SRC_NONE` immediately if called with `PRIMASK != 0`.
- `LPDS | FPDS | LPLVDS` wake latency (`tWUSTOP > 100 us`, `~110–145 us` typ vs `86.8 us/byte` at `115200 8N1`) drops the first UART start byte (`0xFD`) on `PA10` EXTI wake; `Path B` (`PC10` direct EXTI) is therefore primary.
- Calls `uart_ble_flush_tx()` and `uart_ble_set_clock_gate()` directly via `hal/uart_ble.h`.
