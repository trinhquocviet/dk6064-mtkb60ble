# `firmware/common/nrf51/src/uart_proto.c` & `uart_proto.h`

## Purpose
Interrupt-driven `NRF_UART0` (`115200 8N1`, `P0.09` TX, `P0.11` RX) with a strict `0xFD`-synced binary frame parser (`FD .. FF`, `20 B` max) and encoder. Adds idle suspend: when the link is idle and the STM32 RX line is idle, the UART pins are released and the peripheral is disabled so the nRF does not hold the UART clock path. A falling edge on `P0.11` (`GPIOTE` sense) resumes it. 100% host-testable under `-DHOST_TEST`.

Scope note: suspend reduces idle UART activity only. It is a partial mitigation for `RC-2` (see `docs/mtkb60ble/battery.md`). The full `RC-2` closure still needs hardware current measurement. The `RC-1` HardFault and `RC-2` UART draw are not proven fixed by host tests.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `UART_RX_RING_SIZE`, `UART_TX_RING_SIZE` | `128U`, `64U` | RX ring, TX ring |
| `UART_NAME_FRAME_LEN`, `UART_FRAME_MAX_LEN` | `BLE_NAME_MAX + 4U` (`20`), same | BLE name frame length, which is also the longest frame |
| `UART_PARSER_STALE_TICKS` | `25UL` | Partial frame expiry (`~24 ms` at `1024 Hz`). Suspend is refused while a partial frame exists. |
| `uart_cmd_type_t` | `enum` | `UART_MSG_NONE`, `KEYBOARD`, `CONSUMER`, `SYSTEM`, `BATTERY`, `UNPAIR`, `SET_CH`, `QUERY_MODE` |
| `uart_cmd_t` | `struct` | Decoded command (`type`, `mods`, `keys[6]`, `usage16`, `battery_pct`, `channel`) |
| `uart_parser_t` | `struct` | Streaming parser state (`buf`, `len`, `expected_len`, `last_rx_tick`) and counters (`ok_frames`, `resyncs`, `bad_frames`, `ignored_cmds`, `dfu_rejected`) |
| `APP_IRQ_PRIORITY_UART` | `1UL` (`nrf51_common.h`) | `UART0` IRQ priority. Level 1 is inside the S130 critical-region mask (`sd_nvic_critical_region_*`). Assumption: the critical region masks app levels 1 and 3 (`UNVERIFIED` on hardware). |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `uart_proto_parser_init` | `(uart_parser_t *p) -> void` | Clears buffer, lengths, and counters. |
| `uart_proto_parser_feed`, `uart_proto_parser_feed_tick` | `(uart_parser_t *p, uint8_t byte, [uint32_t now_ticks,] uart_cmd_t *out) -> bool` | Syncs on `0xFD`; resyncs immediately on a mid-frame `0xFD`; expected length `11 B` for `0x00/0x04/0x07..0x09`, `5 B` for `0x0B/0x0C/0x0D/0x10`. Drops `0x0E` (`dfu_rejected++`) and unknown opcodes (`ignored_cmds++`) without desync. Validates trailing `0xFF` before returning `true`. |
| `uart_proto_parser_expire`, `uart_proto_expire_stale` | `(uart_parser_t *p, uint32_t now_ticks) -> bool` / `(uint32_t now_ticks) -> void` | Discards a partial frame older than `UART_PARSER_STALE_TICKS` and increments `bad_frames++`. |
| `uart_proto_parser_is_idle` | `(const uart_parser_t *p) -> bool` | True when `p->len == 0U`. |
| `uart_proto_init` | `void -> void` | Configures `P0.09` output HIGH and `P0.11` input, `115200 8N1`, `RXDRDY`/`ERROR` IRQs at `APP_IRQ_PRIORITY_UART`, starts `STARTRX`. |
| `uart_proto_deinit` | `void -> void` | Brief spin for pending TX, disables `UART0_IRQn`, `STOPRX`/`STOPTX`, `ENABLE = 0`, disconnects `PSELTXD`/`PSELRXD`, sets `P0.09`/`P0.11` to `0x00000002` (disconnected input). |
| `uart_proto_is_inited`, `uart_proto_is_idle` | `void -> bool` | Driver enable state; RX ring, TX engine, and parser all idle. |
| `uart_proto_is_suspended` | `void -> bool` | True while the peripheral is disabled by idle suspend. |
| `uart_proto_overrun_count` | `void -> uint32_t` | Counts `ERRORSRC` overrun events (`UART_ERRORSRC_OVERRUN_Msk`) seen by the ISR. |
| `uart_proto_service_idle` | `(uint32_t now_ticks) -> void` | Called from `main` each loop. Suspends the UART when the ring is empty, no TX is active, the parser is idle, and `policy_uart_idle_due()` holds (`POLICY_UART_IDLE_TICKS` = `22` ticks since last activity, AUD-149). Suspend runs inside a critical region; if `P0.11` is already low, resume runs immediately. |
| `uart_proto_on_rx_sense` | `void -> void` | Called from the `GPIOTE` ISR on any `PORT` event while suspended. Resumes the UART without reading `P0.11`: the `0xFF` wake byte is low only for its `8.7 us` start bit, so the line is usually high again when the handler runs. A needless resume re-suspends after `POLICY_UART_IDLE_TICKS`. The line-low check stays in `suspend_now()`, which refuses to stay suspended when `P0.11` is already low. |
| `uart_proto_pop_cmd` | `(uart_cmd_t *out) -> bool` | Drains the RX ring through `uart_proto_parser_feed_tick()` using `power_off_ticks()`. |
| `uart_proto_write` | `(const uint8_t *data, uint16_t len) -> bool` | Resumes the UART first if suspended. Enqueues into the TX ring inside an S130-safe critical region (`sd_nvic_critical_region_*` once SoftDevice is enabled, `PRIMASK` before) and starts `STARTTX` if idle. |
| `uart_proto_send_caps` | `(bool on) -> bool` | Emits `FD 01 01 FF` (Caps on) or `FD 01 02 FF` (Caps off). |
| `uart_proto_send_link_ready` | `(uint8_t ch) -> bool` | Emits `FD 02 <ch> FF` once HID CCCD notifications are enabled. |
| `uart_proto_send_mode` | `(uint8_t ch) -> bool` | Emits `FD 03 <ch> FF` on channel switch or `0x10` query. |
| `uart_proto_send_ble_name` | `(const uint8_t name[BLE_NAME_MAX]) -> bool` | Emits the 19-byte `FD 04 <name[16]> FF` (zero padded, all zero = default name). |
| `uart_proto_send_radio_info` | `(uint8_t image_state) -> bool` | Emits `FD 05 <board> <major> <minor> <patch> <state> FF` with the `BOARD_ID` and `BOARD_RADIO_VERSION_*` of the build. |
| `UART0_IRQHandler` | `void -> void` | Clears `ERROR`/`RXDRDY`/`TXDRDY` events, counts overruns from `ERRORSRC`, buffers RX bytes, shifts TX ring bytes, issues `STOPTX` when the ring drains, and calls `__SEV` on RX so the superloop wakes. |
| `uart_proto_test_reset`, `uart_proto_test_inject_rx`, `uart_proto_test_take_tx`, `uart_proto_test_is_hw_enabled`, `uart_proto_test_parser` | `HOST_TEST` | Reset virtual rings, inject RX, drain TX, inspect mock enable state, read parser counters. |
| `uart_proto_test_set_rx_line`, `uart_proto_test_inject_overrun` | `HOST_TEST` | Drive the mock `P0.11` level used by the suspend race check; force an overrun count. |

## Suspend and Resume Sequence
1. `uart_proto_service_idle()` checks ring empty, `!tx_active`, parser idle, and `policy_uart_idle_due()` inside a critical region.
2. `hal_suspend_pins()`: `INTENCLR`, `STOPRX`/`STOPTX`, `ENABLE = 0`, `PSEL` disconnect, `P0.09` output HIGH (`INPUT_Disconnect`), `P0.11` input `NOPULL` with `SENSE_Low`.
3. If `P0.11` is already low after arming sense, resume runs at once (race close).
4. `uart_proto_on_rx_sense()` (any GPIOTE PORT event while suspended, no line read) or `uart_proto_write()` resumes: `P0.11` sense disabled, `PSEL` reconnect, events cleared, `ERRORSRC = 0x0F`, `ENABLE`, `INTENSET = RXDRDY | ERROR`, `STARTRX`.

The nRF side does not wait for an HFCLK restart on resume. The STM32 `2 ms` wake settle (`UART_BLE_WAKE_SETTLE_MS`) is the only guard; `UNVERIFIED` on hardware.

## Hardware Registers & Notes
- `NRF_UART0->BAUDRATE = UART_BAUDRATE_BAUDRATE_Baud115200` (`0x01D7E000`).
- `0x0E` DFU is permanently ignored (`dfu_rejected++`) and never triggers any bootloader or flash action.
- Host tests cover suspend/resume ordering, the partial-frame expiry gate, overrun counting, and the RX-low race (`tests/test_nrf51_proto.c`, `test_uart_idle_suspend_and_wake`). They do not measure current.

## Sleep frame (`BOARD_WK_PULSE=1` only)

- `UART_CMD_SLEEP` (`0x12`) is a 5-byte frame `FD 12 5A A5 FF` decoded to `UART_MSG_SLEEP` only when the board header defines `BOARD_WK_PULSE 1`. The two payload bytes must be `UART_SLEEP_KEY0`/`UART_SLEEP_KEY1`; any other value is a `bad_frames` frame, so a single corrupted byte never sleeps the radio. On `BOARD_WK_PULSE 0` boards `0x12` stays an unknown opcode (`ignored_cmds++`) and the image is byte-identical to the one before this change.
- `main()` hands every popped command to `power_off_pulse_on_cmd()` first (see [power_off.md](./power_off.md)); `UART_MSG_SLEEP` never reaches `ble_hid_handle_cmd()`.
- `0x0E` is still rejected (`dfu_rejected`) in every build.

## AUD-143 PAIR command

- `UART_CMD_PAIR` (`0x11`, `nrf51_common.h`) is an 11-byte frame parsed to `UART_MSG_PAIR`. `0x0E` remains rejected (`dfu_rejected`).

## Optional RF24 Transport Switch (`ENABLE_RF24`)

- `UART_MSG_RF_24G` (`uart_cmd_type_t`): decoded from 11-byte `UART_CMD_RF_24G` (`0x05`) with `cmd.channel = buf[2]` (`0` = Unifying, `1` = Legacy) only when `ENABLE_RF24=1`. When `ENABLE_RF24=0`, `0x05` is ignored (`ignored_cmds++`) and `uart_proto_send_mode()` clamps values `>= BOND_SLOTS` to `0`. When `ENABLE_RF24=1`, `uart_proto_send_mode(UART_MODE_RF24)` emits `FD 03 03 FF`. `UART_CMD_FORBIDDEN_DFU` (`0x0E`) remains strictly rejected in all builds.

## BLE name frame

- `UART_CMD_BLE_NAME` (`0x13`): `FD 13 <op> <name[16]> FF` (20 bytes), decoded to `UART_MSG_BLE_NAME` with `uart_cmd_t.name_set` (`op == UART_NAME_OP_SET`) and `uart_cmd_t.name`.
- `UART_CMD_RADIO_UPDATE` (`0x14`): `FD 14 <op> <op ^ 0xA5> FF`, decoded to `UART_MSG_RADIO_UPDATE` with `uart_cmd_t.radio_op`. A wrong key byte or unknown operation drops the frame.
- The frame has no length byte. The name is zero padded, and a frame is a `bad_frames` frame when `op > 1`, a byte is `0x01..0x1F`, `0x7F` or above `0xF4`, or a non-zero byte follows a zero. So `0x0E`, `0xFD` and `0xFF` can never appear inside the payload. UTF-8 never needs those bytes.
- Older radio firmware counts the frame in `ignored_cmds` and sends nothing back.
- `UART_CMD_IDLE_MODE` (`0x15`) is a 5-byte frame `FD 15 <v> <v ^ UART_IDLE_KEY (0xA5)> FF` with `v` `0` or `1`, decoded to `UART_MSG_IDLE_MODE` with `cmd.idle_relaxed = (v == 1)`. A wrong check byte or `v > 1` is a `bad_frames` frame.
