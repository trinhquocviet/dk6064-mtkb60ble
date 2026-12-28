# `firmware/common/nrf51/loader/` (radio loader)

## Purpose
Small program at `0x1B000` (2,468 of 4,096 bytes) that can replace the radio app over the UART: `PC -> USB -> STM32 -> UART -> loader`. It is written once over SWD. It never writes the MBR, the SoftDevice, itself, the bonds, the 2.4 GHz data or UICR.

| File | Contents |
| --- | --- |
| `loader_core.{c,h}` | Protocol, checks and image state. No registers; runs in host tests |
| `loader_main.c` | UART, timer, flash, start of the app, System OFF |
| `loader_startup.c` | Vectors and RAM setup. Every fault resets the chip |
| `../ld/nrf51822_loader.ld` | Flash `0x1B000` 4 KB, RAM `0x20002080` |

## Start sequence
1. Clear `RESETREAS`. Protect `0x00000..0x1BFFF` against writes (`PROTENSET0`, regions 0..27).
2. `GPREGRET = 0x5C`: mark the image as confirmed, start the app.
3. Wake from System OFF with a usable image: start the app at once, so typing is not delayed.
4. Other resets: listen on the UART for 30 ms, then start the app.
5. `GPREGRET = 0x5B` or no usable image: wait 10 s for the first message, 60 s after that. Then start the app if it is usable, otherwise `power_down()` into System OFF: enable `PIN_WK` input buffer, sample `WK`; if `WK` is LOW arm `WK` `SENSE_High` (reset `PIN_UART_RX`), and if `WK` is HIGH disconnect `PIN_WK` (`SENSE_Disabled`) and arm `PIN_UART_RX` `SENSE_Low` with pull-up so an unbootable image sleeps while idle (waking only while UART traffic continues, and zero spurious wake on T1->T2) while still waking on UART start bits for `radio-flash` in `AUTO` or `FORCE_BLE`.

The app is started with `sd_softdevice_vector_table_base_set(0x1C000)`. A trial image is counted on every start except a wake from System OFF (an image that hangs never gets there); after 3 starts without confirmation the loader keeps control, so a new image that hangs is recovered by a power cycle.

## UART frames (115200 8N1)
`FB <len> <type> <payload> <crc16 lo> <crc16 hi>`, CRC-16/CCITT-FALSE over `len`, `type`, `payload`. The answer has the type with `0x80` set and a status byte first. Nothing is answered before a valid hello.

| Type | Payload | Answer after the status |
| --- | --- | --- |
| `LOADER_MSG_HELLO` `0x01` | `"MRDL"` | Loader version, board ID, image state, image version |
| `LOADER_MSG_BEGIN` `0x02` | 20-byte image header | none. Erases the image record first |
| `LOADER_MSG_DATA` `0x03` | Word offset (2 bytes), up to 24 bytes | Next word offset. The last block may be repeated |
| `LOADER_MSG_END` `0x04` | none | none. Checks the CRC-32 in flash, then writes the record |
| `LOADER_MSG_BOOT` `0x05` | none | none. Starts the app |

## Data Structures & Constants
| Symbol | Purpose / Constraints |
| --- | --- |
| `LOADER_VERSION` | `3`. Version 1 also counted wakes and ignored a confirm on the last allowed start; version 2 used `PIN_WK` `SENSE_High` unconditionally in `power_down()`; version 3 switches to `PIN_UART_RX` `SENSE_Low` when `WK` is already high |
| `LOADER_FRAME_START`, `LOADER_PAYLOAD_MAX`, `LOADER_FRAME_OVERHEAD`, `LOADER_FRAME_MAX`, `LOADER_BLOCK_MAX`, `LOADER_REPLY_FLAG` | Frame limits: `0xFB`, 26, 5, 31, 24, `0x80` |
| `LOADER_OK`, `LOADER_ERR_HEADER`, `LOADER_ERR_BOARD`, `LOADER_ERR_SIZE`, `LOADER_ERR_SEQUENCE`, `LOADER_ERR_CRC`, `LOADER_ERR_VECTORS`, `LOADER_ERR_FLASH`, `LOADER_ERR_NO_IMAGE` | Status `0..8` |
| `loader_wake_mode_t` | `LOADER_WAKE_WK_HIGH`, `LOADER_WAKE_UART_LOW` — System OFF wake pin choice when no bootable image exists |
| `loader_ops_t` | Hardware access: send, erase page, write words, read flash |
| `loader_t` | Receive buffer, session flags, next offset, header of the image being written |

## Public Functions
| Function | Behavior |
| --- | --- |
| `loader_crc32`, `loader_crc16` | zlib CRC-32; CRC-16/CCITT-FALSE |
| `loader_init` | Clears the state, sets the hardware access and board ID |
| `loader_feed` | Takes one byte; `true` when a valid frame was handled |
| `loader_drop_partial` | Forgets a half-received frame (10 ms gap or UART error) |
| `loader_image_state`, `loader_can_boot` | State from the record; trial and confirmed images can start |
| `loader_confirm`, `loader_note_boot` | Write the confirmed mark; count one start of a trial image, not a wake. Confirm also works on the last allowed start: only a running app can ask for it |
| `loader_power_down_wake_mode` | Pure decision for `power_down()`: returns `LOADER_WAKE_UART_LOW` when `wk_high` is true, else `LOADER_WAKE_WK_HIGH` |

## Notes
- Checked on DK6064 `[VERIFIED]`: start of the app in 2.4 GHz mode without a bootloader address in UICR, `PROTENSET0` reads back `0x0FFFFFFF`. 10 of 10 updates verified outside debug mode. Start in BLE mode: BLE advertising name verified on host.
- While the keyboard is on USB the radio sleeps between requests, so every `radio-info` wakes it through the loader.
- `hw_erase_page` and `hw_write_words` refuse any address outside `0x1C000..0x3BFFF`.
- `make -C firmware/common/nrf51 test` runs `tests/test_loader.c`: wrong board, bad CRC, wrong order, repeated blocks, power loss at every flash step, 3 starts without confirmation.
- Known limit: an image that was confirmed and hangs later without a reset still needs SWD. If a `radio-flash` update is interrupted or fails, keep USB connected and re-run `kbdctl.py radio-flash <file>.upd --unlock` immediately (do not leave on battery with no valid radio image).
