# `firmware/common/stm32/src/hal/adc_batt.c` & `adc_batt.h`

## Purpose
Hybrid battery estimator combining hardware `VREFINT` (`ADC1_IN17` @ `0x1FFF7A2A`) LDO-dropout empty detection (`LOW 15%` / `CRIT 5%` with `+40 mV` hysteresis and 3-sample consecutive streak filter) with optional state-time coulomb integration in microampere-milliseconds. Reports coarse `100 / 15 / 5` only until coulomb constants are calibrated.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `BATT_PCT_OK`, `BATT_PCT_LOW`, `BATT_PCT_CRIT` | `100U`, `15U`, `5U` | Coarse `VDDA` empty-anchor battery levels |
| `BATT_TIER_ACTIVE`, `BATT_TIER_LIGHT_STOP`, `BATT_TIER_DEEP_SLEEP`, `BATT_TIER_USB_SUSPEND` | `0U..3U` | Power state index passed to `adc_batt_accumulate_state()` |
| `BATT_FULL_CHARGE_MS` | `14400000UL` | Sustained USB charging duration required to reset coulomb consumption to `100%` |
| `adc_batt_state_t` | `struct` | Stores `vdda_mv`, `vref_raw`, `pct`, `anchor_pct`, 3-sample streak counters, `coulomb_calibrated`, per-tier currents, thresholds, and `used_uams` accumulator |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `adc_batt_init` | `(adc_batt_state_t *st) -> void` | Initializes state to uncalibrated coarse mode (`100%`, `3300 mV`). |
| `adc_batt_calc_vdda_mv` | `(uint16_t vref_raw, uint16_t cal) -> uint16_t` | Computes `3300 * cal / vref_raw` clamped to `1800..3600 mV` (`3300` on zero input). |
| `adc_batt_vdda_to_level` | `(uint16_t vdda_mv, uint8_t prev) -> uint8_t` | Maps `VDDA` to `100 / 15 / 5` using default `3120 / 2950 mV` thresholds and `+40 mV` recovery hysteresis. |
| `adc_batt_vdda_to_level_cfg` | `(uint16_t vdda_mv, uint8_t prev, uint16_t low_mv, uint16_t crit_mv) -> uint8_t` | Same hysteresis mapping parameterized with bench-calibrated thresholds (`CRIT -> OK` requires `>= low_mv + 40 mV`, otherwise steps through `LOW`). |
| `adc_batt_apply_sample` | `(adc_batt_state_t *st, uint16_t raw, uint16_t cal) -> void` | Requires 3 consecutive low/crit samples to drop anchor level while allowing immediate step recovery; clamps coulomb estimate to empty anchor. |
| `adc_batt_configure_coulomb` | `(adc_batt_state_t *st, cap_mah, active_ua, light_ua, deep_ua, susp_ua, low_mv, crit_mv) -> void` | Enables fine percentage estimation once battery capacity and per-state currents are calibrated. |
| `adc_batt_accumulate_state` | `(adc_batt_state_t *st, uint8_t tier, uint32_t dt_ms) -> void` | Clears `usb_charge_ms` whenever draining off USB (`tier != BATT_TIER_USB_SUSPEND`) and integrates integer `uA * ms` expenditure for battery tiers (`BATT_TIER_USB_SUSPEND` drains `0 uA` while USB powers the board) without producing synthetic percentages when uncalibrated. |
| `adc_batt_record_usb_charge` | `(adc_batt_state_t *st, uint32_t dt_ms) -> void` | Clears `usb_charge_ms` when `dt_ms == 0UL` (unplug reset), prevents `uint32_t` wraparound, and resets `used_uams` to `0` after `BATT_FULL_CHARGE_MS` sustained USB attachment. |
| `adc_batt_sample_hw` | `(adc_batt_state_t *st) -> void` | Sets `ADCPRE` (`/4`, `<= 12 MHz`), stabilizes `TSVREFE` (`15 us`), takes 4 conversions on `ADC1_IN17` at 480 cycles, skips `adc_batt_apply_sample` if any conversion times out (`valid < 4U`), and immediately disables `ADON | TSVREFE | ADC1EN`. |
| `adc_batt_test_set_hw_raw` | `(uint16_t raw, uint16_t cal) -> void` | `HOST_TEST` mock ADC sample injector. |

## Hardware Registers & Notes
- Touches `RCC->APB2ENR_ADC1EN`, `ADC->CCR_TSVREFE`, and `ADC1->{SMPR1,SQR1,SQR3,CR1,CR2,SR,DR}`.
- Always clears `ADON | TSVREFE | ADC1EN` immediately after each 4-sample burst so standby quiescent draw returns to zero.
