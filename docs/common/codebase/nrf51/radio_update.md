# `firmware/common/nrf51/src/radio_image.h`, `radio_update.{c,h}`

## Purpose
`radio_image.h` is the one place for the flash map and image format shared by the radio app, the loader ([loader.md](./loader.md)) and the host tool (`scripts/radio_image.py`). `radio_update.c` is the app side of a radio update: it reports the version, and restarts the chip into the loader when asked.

## Data Structures & Constants
| Symbol | Value | Purpose / Constraints |
| --- | --- | --- |
| `RADIO_LOADER_BASE`, `RADIO_LOADER_SIZE` | `0x1B000`, `0x1000` | Loader, 4 KB, written over SWD only |
| `RADIO_APP_BASE`, `RADIO_APP_MAX` | `0x1C000`, `0x1FC00` | Radio app, up to 127 KB (`0x1C000..0x3BBFF`) |
| `RADIO_RECORD_ADDR`, `RADIO_FLASH_PAGE` | `0x3BC00`, `1024` | Image record page, just below the bond store (`0x3C000`) |
| `radio_image_header_t` | 20 bytes | `magic`, `board`, `version[3]`, `length`, `crc32` of the app, `header_crc32` of the first 16 bytes (both zlib CRC-32) |
| `radio_image_record_t` | 36 bytes | Header, `confirmed`, `trial[RADIO_TRIAL_MAX]`. Words only go from erased to written, so no page erase is needed after an update |
| `RADIO_IMAGE_MAGIC`, `RADIO_CONFIRM_MAGIC`, `RADIO_TRIAL_MAX` | `0x5544524D`, `0x4B4F4F4B`, `3` | Header mark, "confirmed" mark, starts allowed before confirmation |
| `RADIO_GPREGRET_ENTER`, `RADIO_GPREGRET_CONFIRM` | `0x5B`, `0x5C` | Request kept over the reset. Must differ from the 2.4 GHz value `0xA4` |
| `RADIO_OP_INFO`, `RADIO_OP_ENTER`, `RADIO_OP_CONFIRM`, `RADIO_OP_KEY` | `0`, `1`, `2`, `0xA5` | Operation byte of the `0x14` frame; the next byte is `op ^ 0xA5` |
| `RADIO_STATE_NONE`, `RADIO_STATE_TRIAL`, `RADIO_STATE_CONFIRMED`, `RADIO_STATE_REJECTED` | `0..3` | Image state; `REJECTED` (3 starts without confirmation) is only reported by the loader |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `radio_update_image_state` | `(void) -> uint8_t` | Reads the record: no record, trial or confirmed |
| `radio_update_handle` | `(uint8_t op) -> void` | Info: sends `FD 05`. Enter: asks for a restart into the loader. Confirm: same, only for a trial image |
| `radio_update_poll` | `(void) -> void` | Called in the main loop. Waits for pending bond writes, sets `GPREGRET`, resets. In 2.4 GHz mode (SoftDevice off) it saves bonds offline and writes the register directly |
| `radio_update_test_reset` | `(void) -> void` | Host tests only: clears the pending request; `radio_update_test_record` replaces the flash record |

## Notes
- A confirm goes through a reset on purpose: it proves that the new app can get back into the loader before the image is marked good.
- The 2.4 GHz or BLE mode is stored in flash, so it survives the update.
