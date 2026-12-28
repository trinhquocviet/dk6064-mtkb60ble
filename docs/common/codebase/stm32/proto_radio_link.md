# `firmware/common/stm32/src/protocol/radio_link.{c,h}`

## Purpose
STM32 side of a radio update. Carries one message at a time between USB (`0xFD 0x13`, [proto_vial_hid.md](./proto_vial_hid.md)) and the radio loader ([loader.md](../nrf51/loader.md)). It does not know the image format; the host tool drives the update.

## Data Structures & Constants
| Symbol | Purpose / Constraints |
| --- | --- |
| `radio_link_state_t` | `RADIO_LINK_OFF` 0, `RADIO_LINK_OPENING` 1 (sending hello), `RADIO_LINK_OPEN` 2 (loader answered) |
| `radio_link_t` | State, expected answer, last answer, receive buffer, timers |
| `RADIO_LINK_FRAME_START`, `RADIO_LINK_PAYLOAD_MAX`, `RADIO_LINK_ANSWER_MAX`, `RADIO_LINK_OVERHEAD`, `RADIO_LINK_REPLY_FLAG` | `0xFB`, 26, 16, 5, `0x80` |
| `RADIO_LINK_MSG_HELLO`, `RADIO_LINK_MSG_LAST` | `1`, `5`. The host can only send types 2..5 |
| `RADIO_LINK_HELLO_MS`, `RADIO_LINK_GAP_MS`, `RADIO_LINK_HOST_TIMEOUT_MS` | 8 ms between hellos, 20 ms gap drops a half frame, link closes after 10 s without a USB request |

## Public Functions
| Function | Parameters & Return | Behavior |
| --- | --- | --- |
| `radio_link_start`, `radio_link_stop` | `(link, now_ms)`, `(link)` | Begin with hellos; clear everything |
| `radio_link_active` | `(link) -> bool` | Link is opening or open |
| `radio_link_send` | `(link, type, payload, len) -> bool` | Sends one message; only when open |
| `radio_link_note_host` | `(link, now_ms)` | Restarts the 10 s host timeout |
| `radio_link_poll` | `(link, now_ms) -> bool` | Reads the UART, sends hellos, `false` when the host is gone |

## Notes
- Only hellos are sent until the loader answers, so a radio without the loader never receives update data.
- While the link is active, key reports and commands to the radio are muted and the keyboard does not sleep (`app/app_radio.c`). USB typing keeps working.
