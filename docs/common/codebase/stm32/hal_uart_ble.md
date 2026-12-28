# `firmware/common/stm32/src/hal/uart_ble.c` & `uart_ble.h`

## Purpose
Drives the `USART1` (`115200 8N1`) link between `STM32F401RBT6` (`PA9` TX / `PA10` RX, AF7) and `nRF51822-QFAA` plus the `PA15` wake-control line (`WK_PIN`), maintaining exact baud scaling across `16 MHz` HSI battery and `48 MHz` HSE PLL USB transitions (`uart_ble_set_pclk()`), low-power clock gating before STOP (`uart_ble_set_clock_gate()`), `PRIMASK`-safe RX/TX ring accessors, and a clean falling sleep edge (`wk_pin_sleep_edge()`).

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `UART_BLE_BAUD` | `115200UL` | Fixed `8N1` link rate between STM32 and `nRF51822-QFAA` |
| `UART_BLE_RX_RING_SIZE`, `UART_BLE_TX_RING_SIZE` | `64U`, `64U` | Interrupt-driven circular RX and TX byte buffers |
| `UART_BLE_LAST_RX_MAX` | `16U` | Rolling tail buffer exposed cleanly via `0xFD 0x06` telemetry |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `uart_ble_calc_brr` | `(uint32_t apb2_hz) -> uint32_t` | Computes rounded `(apb2_hz + 57600) / 115200` (`139` @ `16 MHz`, `417` @ `48 MHz`). |
| `uart_ble_init` | `(uint32_t apb2_hz) -> void` | Configures `PA9`/`PA10` AF7 pull-up fast, enables `USART1` clock, sets `BRR`/`CR1` (`TE \| RE \| RXNEIE \| UE`), and enables `USART1_IRQn` (prio 2). |
| `uart_ble_set_pclk` | `(uint32_t apb2_hz) -> void` | Records `s_apb2_hz`; when initialized and clock-enabled, flushes TX cleanly before temporarily clearing `UE`, updating `BRR`, and re-enabling `UE`. Safe before `uart_ble_init()`. |
| `uart_ble_set_clock_gate` | `(bool enable) -> void` | Flushes pending TX, disables `USART1` IRQ/`UE`, drives `PA9` (`PIN_UART_TX`) Push-Pull HIGH (`gpio_write(..., true)` before `GPIO_MODE_OUT`, `GPIO_PULL_NONE`) instead of weak `40 kOhm` AF pull-up, and clears `RCC_APB2ENR_USART1EN` before STOP; restores clock, `PA9` `GPIO_MODE_AF` (`AF7`, `GPIO_PULL_UP`, `GPIO_SPEED_FAST`) before `UE`, `BRR`, `CR1`, and IRQ cleanly after wake. |
| `uart_ble_flush_tx` | `void -> void` | Boundedly drains TX ring into `USART1->DR` and waits for `USART_SR_TC` (safe no-op if uninitialized or gated). |
| `uart_ble_tx_busy` | `void -> bool` | `PRIMASK`-preserving check returning `true` while SW TX ring is non-empty or `USART_SR_TC == 0`. |
| `uart_ble_write` | `(const uint8_t *buf, uint16_t len) -> bool` | Rejects `len > 63` (ring capacity `UART_BLE_TX_RING_SIZE - 1U`) or gated UART. When a wake is due, sends `UART_BLE_WAKE_BYTE` (`0xFF`) first, flushes, then waits `UART_BLE_WAKE_SETTLE_MS` (`2 ms`) before the frame. A wake is due after gate-off, gate-on, init, or when more than `UART_BLE_WAKE_IDLE_MS` (`20 ms`) passed since the last frame. Otherwise waits boundedly draining TXE (enabling `TXEIE`) when free ring space `< len`, enqueues the frame atomically under `PRIMASK`, and returns `false` on timeout without partial writes. The `0xFF` wake prefix is a single byte, `UNVERIFIED` against the nRF51 UART parser on hardware (see `docs/mtkb60ble/codebase/nrf51/uart_proto.md`). |
| `UART_BLE_WAKE_BYTE`, `UART_BLE_WAKE_IDLE_MS`, `UART_BLE_WAKE_SETTLE_MS` | `0xFFU`, `10UL`, `2UL` | Wake prefix byte, idle threshold for re-waking the nRF51 after its UART idle suspend (AUD-149; must stay at least 10 ms below the nRF51 tail `POLICY_UART_IDLE_TICKS`), and settle delay after the wake byte (`2 ms` settle unchanged, `UNVERIFIED` on hardware). |
| `uart_ble_test_wake_count` | `void -> uint32_t` (`HOST_TEST`) | Number of wake prefixes emitted since the last `uart_ble_test_reset`. |
| `uart_ble_request_wake` | `void -> void` (all builds) | Sets `s_wake_due` so the next `uart_ble_write()` sends `0xFF` then the `2 ms` settle, regardless of `millis()`. Called from `rtc_lpm.c` `finalize_stop_exit()` (every target STOP exit that entered STOP) and from each host-simulated STOP entry (`lpm_enter_stop_masked_vbus`, `lpm_enter_stop_ms_vbus`, `lpm_enter_usb_suspend_stop`). Needed because STOP freezes `millis()`, so the `20 ms` idle check alone cannot detect a sleep. |
| `uart_ble_read_byte` | `(uint8_t *out) -> bool` | Pops one byte from `s_rx_ring` while preserving `PRIMASK`. |
| `uart_ble_rx_available`, `uart_ble_rx_total` | `void -> uint16_t` / `uint32_t` | Returns buffered RX count (`PRIMASK`-safe) and monotonic received byte count. |
| `uart_ble_get_last_rx` | `(uint8_t out[16]) -> uint8_t` | Copies up to 16 recent RX bytes while saving and restoring `PRIMASK` (never calls `__enable_irq()`). |
| `USART1_IRQHandler` | `void -> void` | Reads `SR` + `DR` to clear `ORE \| NE \| FE \| PE`, pushes clean RX bytes into ring + rolling tail, and drains TX ring on `TXE`. |
| `wk_pin_init`, `wk_pin_set`, `wk_pin_is_high` | `void` / `(bool high)` | Reclaims `PA15` from `JTDI` (`AF0`) to `GPIO_MODE_OUT` LOW (leaving `PA13`/`PA14` SWD intact) and drives/queries `WK_PIN`. |
| `UART_BLE_WK_PULSE_MS`, `UART_BLE_SLEEP_GUARD_MS`, `UART_BLE_FRAME_START`, `UART_BLE_FRAME_END`, `UART_BLE_CMD_SLEEP`, `UART_BLE_SLEEP_KEY0`, `UART_BLE_SLEEP_KEY1` | `5UL`, `2UL`, `0xFDU`, `0xFFU`, `0x12U`, `0x5AU`, `0xA5U` | `BOARD_WK_PULSE=1` only: wake pulse length, gap after the sleep frame, and the `FD 12 5A A5 FF` frame bytes (mirror of `nrf51_common.h`) |
| `wk_pin_set` (`BOARD_WK_PULSE=1`) | `(bool high)` | `high` gives `PA15` HIGH for `UART_BLE_WK_PULSE_MS`, then LOW, and records "radio awake"; `false` only clears the record. The pin is LOW whenever the function returns. Blocking `5 ms` |
| `wk_pin_sleep_edge` (`BOARD_WK_PULSE=1`) | `(uint32_t pulse_ms)` | `pulse_ms` ignored. Flushes TX, sends the sleep frame through `uart_ble_write()` (wake byte first when due), flushes again, waits `UART_BLE_SLEEP_GUARD_MS` so the radio pops the frame before any later pulse, clears the record. Sent even when the record says "asleep" so a radio that kept awake after a lost frame is corrected |
| `wk_pin_sleep_edge` | `(uint32_t pulse_ms) -> void` | Calls `uart_ble_flush_tx()` first so TX is idle, then drives a clean `HIGH -> LOW` falling edge on `PA15` (if already LOW, asserts HIGH for `pulse_ms` / `50 ms` default, then drops LOW) so `nRF51822` enters sleep cleanly. |
| `uart_ble_test_reset`, `uart_ble_test_inject_rx`, `uart_ble_test_take_tx`, `uart_ble_test_get_pclk`, `uart_ble_test_is_gated`, `uart_ble_test_set_tx_busy`, `uart_ble_test_set_tx_stall`, `uart_ble_test_last_flush_mhz`, `uart_ble_test_sleep_edge_count` | `HOST_TEST` helpers | Reset driver state, inject RX bytes, pop captured TX frames, model 63 B TX ring + TXE stall, record clock-switch flush MHz (`hal/clock.c` flushes TX before switching `RCC->CFGR`), inspect PCLK/gating/sleep-edge count, and simulate `tx_busy`. |

## Hardware Registers & Notes
- Touches `RCC->APB2ENR_USART1EN`, `USART1->{SR,DR,BRR,CR1,CR2,CR3}`, `NVIC` `USART1_IRQn`, and `GPIOA` (`PA9`, `PA10`, `PA15`).
- Preserves caller `PRIMASK` in every accessor (`__get_PRIMASK` / `__set_PRIMASK`).

## `BOARD_WK_PULSE` (DK6064)
`BOARD_WK_PULSE` (`board.h`, `0` MTKB60BLE, `1` DK6064) selects the `WK_PIN` method for `wk_pin_set` and `wk_pin_sleep_edge`. With `0` the code and the image are unchanged (level method, `50 ms` falling edge). Protocol, radio state table, failure cases and delays: [dk6064 `wk_pulse.md`](../../../dk6064/codebase/nrf51/wk_pulse.md). Callers (`power_save.c`, `app_output.c`) keep their sequence; the `delay_ms(20)` before `sleep_wk_pin` is harmless.
