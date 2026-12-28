# `WK_PIN` pulse method and sleep frame (`BOARD_WK_PULSE=1`)

## Purpose
DK6064 has an LED on the `WK_PIN` net (about `1.4 mA` while HIGH, `Inference`), so the net must rest LOW. MTKB60BLE keeps the level method (`BOARD_WK_PULSE 0`, images byte-identical). Code: `firmware/common/nrf51/src/{power_off,uart_proto,main}.c` and `firmware/common/stm32/src/hal/uart_ble.c`. Byte-level details: [power_off.md](../../../common/codebase/nrf51/power_off.md), [uart_proto.md](../../../common/codebase/nrf51/uart_proto.md), [hal_uart_ble.md](../../../common/codebase/stm32/hal_uart_ble.md).

## Protocol
| Item | Value | Why |
| --- | --- | --- |
| `WK_PIN` rest level | LOW, `PA15` push-pull (also in STOP) | LED current zero; `P0.00` has no pull |
| Wake | HIGH pulse of `UART_BLE_WK_PULSE_MS = 5 ms`, then LOW | `SENSE` high on `P0.00` raises `DETECT`, which wakes System OFF with a reset. `DETECT` is asynchronous, so `>= 3` `32.768 kHz` periods (about `92 us`) is the least that can work (`Inference`, the nRF51 documents no minimum). `5 ms` is `> 50x` margin, longer than any entry window (a few us) so a pulse that starts just before `sd_power_system_off()` still wakes it, shorter than the radio boot, and costs `1.4 mA x 5 ms = 7 uC` per wake (`< 0.1 uA` average at 1000 wakes per day). `UNVERIFIED` on hardware: measure the minimum and keep the margin |
| Sleep request | `FD 12 5A A5 FF` (STM32 to radio) | Free opcode on both sides. The two payload bytes make a single corrupted byte harmless. `0x0E` unused |
| Awake pulse | ignored by BLE, latched as an event | Harmless when the STM32 wrongly thinks the radio sleeps |
| Wake byte `0xFF` and idle suspend on `P0.09` | unchanged | The sleep frame goes through `uart_ble_write()`, so the `0xFF` prefix and `2 ms` settle apply when due |

## Radio state table
| State | Entered by | Left by |
| --- | --- | --- |
| `AWAKE` | reset (pulse), `ble_hid_resume_from_abort()` | sleep frame to `SLEEP_PENDING`; silence `>= POWER_OFF_FALLBACK_TICKS` (`1 h`) to `SOFT_IDLE` |
| `SLEEP_PENDING` | `UART_MSG_SLEEP` popped (never clears a latched pulse) | `uart_proto_is_idle()` and no flash busy to `ble_hid_prepare_sleep()` then `power_off_commit_system_off()`; any pulse, any port event and any other valid frame cancels it back to `AWAKE` |
| `OFF` | `sd_power_system_off()` with `P0.00` `SENSE` high and `P0.00` LOW, no pulse latched | pulse (reset to `AWAKE`) |
| `SOFT_IDLE` | fallback: `ble_hid_prepare_sleep()` without System OFF | any valid frame or pulse: `ble_hid_resume_from_abort()` to `AWAKE` |

Silence timer: reset by boot, every decoded frame and every pulse. `SOFT_IDLE` keeps System ON (BLE stopped, UART idle suspend and `SENSE` armed) so the first key after a fallback is not lost: its frame resumes advertising and the report hold keeps it until the link is up. Current in `SOFT_IDLE` is a few uA (`Inference`, not measured).

## Failure cases
| Case | Handling |
| --- | --- |
| Sleep frame lost or corrupted | Parser drops it (`bad_frames`); the STM32 believes the radio sleeps, so its next key pulses (ignored by an awake radio) and sends. The radio sleeps after `1 h` of silence via `SOFT_IDLE` at the latest. Cost: radio awake up to `1 h` (`~150 uA` if connected) after a corruption that needs a UART error on a short trace |
| STM32 resets or hangs while the radio is awake | Radio silence timer fires after `1 h` and moves to `SOFT_IDLE`. A reset STM32 re-syncs at boot (`power_save_init`): BLE mode pulses, then sends all-keys-up frames (`main.c`), USB mode sends the sleep frame (`!transport_init_done` path) |
| STM32 resets while the radio is in System OFF | While in reset `PA15` (`JTDI`) is pulled up against the LED, which gives about `1.7..2.0 V`: below the guaranteed HIGH level, so the radio may or may not wake. If it reads HIGH it also masks the UART wake until the STM32 drives `PA15` LOW at `wk_pin_init`. `power_save_init` then brings both chips into step; the next sleep frame or the silence timer puts it back to sleep. A radio waking in a loop is impossible: commit refuses System OFF while `P0.00` is HIGH |
| Wake pulse during radio shutdown | `GPIOTE PORT` latches `s_pulse` during the whole blocking `ble_hid_prepare_sleep()` (up to `150 + 250 ms`). Commit checks it and the pin, arms `SENSE`, and checks again with `EVENTS_PORT`; any hit aborts and `ble_hid_resume_from_abort()` restarts advertising. Frames the STM32 sends after the pulse wait in the `128 B` RX ring (UART stays enabled during teardown) |
| Pulse and sleep frame in the wrong order | The radio prefers to stay awake: the sleep frame never clears a pulse, and a pulse or any other valid frame after it cancels the request. While a request is pending, every `GPIOTE PORT` event counts as a pulse, so a pulse that ended while a flash erase (about 21 ms) stalled the CPU is still seen. Worst case is a radio that stays awake until the next sleep frame or the 1 h fallback, not a lost key |
| Fallback fires while the STM32 still thinks the radio is awake | `SOFT_IDLE` is System ON: the next frame (after the `0xFF` wake byte resumes the UART) calls `ble_hid_resume_from_abort()`. No key is lost; the host reconnects and the radio holds the report up to `3 s` (the STM32 bridge FIFO holds `1200 ms`). Without STM32 changes this happens only when no frame was sent for `1 h` |
| STM32 in light STOP for minutes, BLE connected, silent | Normal, no sleep: the radio sleeps only on the sleep frame or after `1 h` of silence. Default deep sleep is `300 s`, so the STM32 sends the frame first |
| Deep sleep delay range | `deep_sleep_sec` is `uint16`, set over Vial `0x03` without a bound check (`vial_hid.c`): `0..65535 s`, `0` means never. Values `> 3300 s` and `0` outlast the `1 h` fallback: the radio drops the link (soft idle), the first key then waits for a reconnect instead of arriving at once. No keepalive is used (a STOP wake every few minutes would cost more than the radio's few uA) |
| Stuck key after an STM32 reset | The STM32 sends keyboard, consumer and system all-keys-up frames at boot in BLE mode. The radio never releases keys because of a pulse: a UART start bit can look like one, and that would drop held keys while typing |
| Pulse seen at boot | The wake pulse can still be HIGH when `SENSE` is armed; events within `8` ticks of boot are ignored |

## Delays against MTKB60BLE
| Path | MTKB60BLE | DK6064 | Added |
| --- | --- | --- | --- |
| First key after light STOP (radio awake) | wake byte + `2 ms` settle + frame | same, no pulse (record says awake) | `0` |
| Wake from deep sleep, soft lock or USB to BLE | `WK` HIGH, `ble_wake_ms` wait | pulse `5 ms`, then `ble_wake_ms` wait | `+5 ms` (blocking, `UNVERIFIED` radio boot time) |
| Sleep entry (STM32 side) | `50 ms` HIGH to LOW edge when it was LOW, else immediate | frame + `2 ms` guard | about `-48 ms` or `+2 ms` |
| Sleep entry (radio side) | `21` tick debounce, then teardown | frame parse, then teardown | about `-20 ms` |
| Wake during radio teardown | not possible to miss (level) | abort after teardown (up to `~400 ms`) then advertise | up to `~400 ms` before the link restarts, covered by the `3 s` report hold |
| First key after fallback soft idle | n/a | wake byte, resume, advertise, connect | host reconnect time (seconds, `UNVERIFIED`), no key lost |

## STM32 side rules
1. The deep sleep delay is not clamped. With `0` (never) or more than 3600 s the radio falls back to soft idle after 1 h of silence; the next key resumes advertising and is held until the host reconnects.
2. `PA15` stays push-pull LOW in STOP; `BOARD_UNUSED_PINS` must not contain it.
3. Keep the order `flush_outgoing_reports`, `flush_uart_tx`, `delay_ms(20)`, `sleep_wk_pin` in `power_save.c`, with the USART clock gate after it.
