# `firmware/common/stm32/src/keyboard/matrix.c` & `matrix.h`

## Purpose
Executes fast `5x15` `COL2ROW` matrix scans (`< 0.3 ms`), prepares masked row/column states for STOP wakeup, and implements per-key symmetric `5 ms` debounce (the default) with optional eager press.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `matrix_debounce_t` | `struct` | `{ raw_prev[5], debounced[5], last_change_ms[5][15], debouncing[5], eager_lock[5] }` per-key debounce state |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `matrix_init` | `void -> void` | Configures rows `r0..r4` and cols `c0..c14` as `GPIO_MODE_IN`, `GPIO_PULL_UP`. |
| `matrix_scan_raw` | `(uint16_t raw_out[5]) -> void` | Pre-writes `ODR=0` before driving each row LOW, waits `MATRIX_SETTLE_US` (10 us), reads 15 active-LOW columns, returns row to pull-up, waits `MATRIX_RECOVERY_US` (20 us). A released column has 30 us to rise before the next read, the same gap as the DK6064 stock firmware. Up to `2.0.0`/`2.1.0` the code asked for 30 + 20 us but really waited about 60 + 40 us (`AUD-195`). |
| `matrix_prepare_stop_wake_masked` | `(uint8_t row_mask, uint16_t col_mask) -> void` | Drives masked columns HIGH and masked rows pull-down; sets unmasked pins to `ANALOG`; settles `50 us`. |
| `matrix_masked_row_high` | `(uint8_t row_mask) -> bool` | Checks whether any masked row is already pulled HIGH prior to entering STOP. |
| `matrix_restore_after_stop` | `void -> void` | Restores pull-up scan state via `matrix_init()`. |
| `matrix_debounce_init` | `(matrix_debounce_t *db) -> void` | Zeros debounce arrays and timestamps. |
| `matrix_debounce_step` | `(const uint16_t raw[5], uint32_t now_ms, uint8_t debounce_ms, bool eager, matrix_debounce_t *db) -> bool` | Rows with no change and nothing pending are skipped. Clamps `debounce_ms` to `1..20`; `eager=true` (optional, not the default) reports press immediately (`0 ms` added latency) with `debounce_ms` lockout and full `win_ms` symmetric release stabilization (re-arming `last_change_ms` if raw dropped before lockout expiry); `eager=false` clears `eager_lock` and runs full symmetric debounce; returns `true` on debounced change. |
| `matrix_any_debounced` | `(const matrix_debounce_t *db) -> bool` | Returns `true` if any switch is debounced pressed. |
| `matrix_is_debouncing` | `(const matrix_debounce_t *db) -> bool` | Returns `true` during any press lockout or release stabilization window. |

## Hardware Registers & Notes
- Pure `GPIO` access via `hal/gpio.c`; debounce engine compiles unchanged on host tests (`#ifdef HOST_TEST` + `gpio_test_*`).
