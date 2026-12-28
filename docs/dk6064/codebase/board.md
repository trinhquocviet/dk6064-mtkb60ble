# `firmware/dk6064/stm32/src/board.h` and `keyboard/keymap_default.h`

## Purpose
DK6064 pin map, flash and RAM limits, TinyUF2 handover, STOP wiring and USB identity for the shared STM32 code in `firmware/common/stm32/`. The macro contract is in [board_contract.md](../../common/codebase/stm32/board_contract.md). Hardware facts: [hardware.md](../hardware.md).

## Data Structures & Constants
| Symbol | Value / Expression | Purpose / Constraints |
| --- | --- | --- |
| `MATRIX_ROWS`, `MATRIX_COLS`, `KEYMAP_LAYERS` | `5U`, `15U`, `5U` | `5x15` COL2ROW matrix, layers `L0..L4` |
| `PIN_ROW_0`, `PIN_ROW_1`, `PIN_ROW_2`, `PIN_ROW_3`, `PIN_ROW_4` | `PA1`, `PA2`, `PA3`, `PA5`, `PA4` | Rows; `r3` is `EXTI5` and `r4` is `EXTI4` |
| `PIN_COL_0`, `PIN_COL_1`, `PIN_COL_2`, `PIN_COL_3`, `PIN_COL_4` | `PB4`, `PC4`, `PC5`, `PB1`, `PA7` | Columns `c0..c4` |
| `PIN_COL_5`, `PIN_COL_6`, `PIN_COL_7`, `PIN_COL_8`, `PIN_COL_9` | `PC9`, `PB2`, `PB10`, `PB12`, `PB13` | Columns `c5..c9` |
| `PIN_COL_10`, `PIN_COL_11`, `PIN_COL_12`, `PIN_COL_13`, `PIN_COL_14` | `PB14`, `PB15`, `PC6`, `PC7`, `PC8` | Columns `c10..c14` |
| `PIN_UART_TX`, `PIN_UART_RX`, `PIN_WK_PIN`, `PIN_VBUS_DET` | `PA9`, `PA10`, `PA15`, `PC14` | `USART1`, radio wake (`PA15` also lights the `LCTRL` LED), USB VBUS input with pull-down (own `EXTI14`; never enable LSE) |
| `PIN_USB_DM`, `PIN_USB_DP`, `PIN_SWDIO`, `PIN_SWCLK` | `PA11`, `PA12`, `PA13`, `PA14` | USB FS and SWD |
| `PIN_LED_ESC`, `PIN_LED_CAPS` | `PC3`, `PB5` | Status LEDs, active LOW |
| `PIN_HSE_IN`, `PIN_HSE_OUT` | `PH0`, `PH1` | 16 MHz HSE crystal |
| `BOARD_UNUSED_PINS` | `PA0/6/8/11/12`, `PB0/3/6/7/8/9/11`, `PC0/1/2/10/11/12/13/15` | Swept to analog without pull (`PB7` has no LED). `PB0` is held at or above `VDD` by an unknown external source: analog never drives or pulls it and switches off the input buffer, so a mid-level voltage on battery cannot leak in STOP |
| `BOARD_VBUS_EXTI_MUXED`, `BOARD_IMR_VBUS_LINE`, `BOARD_IMR_VBUS_UART_ALL`, `BOARD_PR_VBUS_UART_ALL`, `BOARD_IMR_UART_LINE`, `BOARD_ROW_MASK_TO_EXTI` | `0`, `EXTI_IMR_MR14`, `MR10 \| MR14`, `PR10 \| PR14`, `armed ? MR10 : 0`, rows 3 and 4 swapped | Dedicated VBUS line; UART RX stays on `EXTI10` (see `hal_rtc_lpm.md`) |
| `BOARD_WK_PULSE` | `1` | `WK_PIN` is a short HIGH pulse (implemented in `uart_ble`) |
| `APP_FLASH_BASE`, `APP_FLASH_MAX_LEN` | `0x08010000UL`, `0x00010000UL` | Sector 4 origin and `64 KB` ceiling |
| `NV_FLASH_BASE`, `NV_FLASH_SIZE`, `NV_FLASH_SECTOR`, `NV_MAGIC`, `NV_DEFAULT_LAYOUT_OPT` | `0x0800C000UL`, `0x00004000UL`, `3U`, `0x444B3632UL` (`"DK62"`), `0x004FU` | Sector 3 NV store; magic ignores old `"DK64"` slots; default layout options `0x004F` (Split Backspace on, ANSI Enter, Row 4 choice 3, Row 5 choice 3) |
| `BOOT_RAM_MAGIC_ADDR`, `BOOT_RAM_MAGIC_UF2`, `BOOT_STACK_MAX_ADDR` | `0x2000FFFCUL`, `0xF01669EFUL`, `0x2000FFF0UL` | TinyUF2 handover and initial SP ceiling |
| `UNLOCK_ROW_0`, `UNLOCK_COL_0`, `UNLOCK_ROW_1`, `UNLOCK_COL_1` | `0U, 0U, 2U, 13U` | Vial unlock `(0,0) + (2,13)` |
| `SPACE_ROW`, `SPACE_COLS_MASK`, `KEY_U_ROW`, `KEY_U_COL` | `4U`, `(1<<4)\|(1<<7)\|(1<<8)`, `1U`, `7U` | `Space+U` soft-lock; Space switch position still to verify (`Unknown`) |
| `BOARD_USB_MANUFACTURER`, `BOARD_USB_PRODUCT`, `BOARD_USB_SERIAL`, `BOARD_USB_HID_NAME`, `BOARD_USB_RAW_HID_NAME` | `DK6064-Custom`, `DK6064`, `vial:f64c2b3c`, `DK6064 Keyboard`, `DK6064 Vial Raw HID` | USB strings (placeholder names) |
| `USB_VID`, `USB_PID` | generated `USB_VID_RELEASE`/`USB_PID_RELEASE` (`0x45D4:0x0111`) | From `vial/dk6064.vial.json` through `usb_id.h` |
| `BATT_LOW_MV_DEFAULT`, `BATT_CRIT_MV_DEFAULT`, `BATT_HYST_MV` | `3120U`, `2950U`, `40U` | Same as MTKB60BLE; not measured on DK6064 (`Inference`) |
| `KEEP_AWAKE_NO_PROGRESS_MS`, `STUCK_KEY_TIMEOUT_MS`, `STUCK_ROW_POLL_MS`, `LIGHT_STOP_MS_DEFAULT`, `SLOW_IDLE_SEC_DEFAULT`, `DEEP_SLEEP_SEC_DEFAULT`, `BLE_WAKE_MS_DEFAULT` | `5000UL`, `600000UL`, `40U`, `50U`, `60U`, `600U`, `20U` | Same as MTKB60BLE |
| `NV_MIGRATE_LAYOUT_OPT` | Function-like macro | Converts the five on/off options of `2.0.0..2.0.4` to the 4-control packing (`0x15` -> `0x4F`, `0x12` -> `0x50`) |
| `FW_VERSION_MAJOR`, `FW_VERSION_MINOR`, `FW_VERSION_PATCH` | `2.1.0` default | Override with `make FW_VERSION=x.y.z` |

## Public Functions
None (header definitions only). `keymap_default.h` holds the `static populate_default_layers()` used by shared `flash_store.c`.

## Host Tests
`make -C firmware/dk6064/stm32 test` runs `zero-comment-check`, `elf-check` (ELF/bin vector table, TinyUF2 `_estack=0x2000FFF0`, CRC-32 stamp, 64 KB limit, and UF2 family `0x57755A57`), `tests/test_board.c` (pin conflicts, EXTI mapping, `WK_PIN` pulse, sleep frame, NV magic and v3 migration, bootloader limits, default keymap + Vial unlock, USB descriptors/reports, LEDs, `app_*`, and built binary verification), `pytest tests` (`tests/test_dk6064_artifacts.py` for DK6064 Vial JSON, `bin2uf2 --board dk6064`, `stamp_image`, and `kbd.boards`), `ruff`, and `check_docs_sync.py`. `dk6064.vial.json` is also checked in `test_vial_json.py`.

## Hardware Registers & Notes
- `keymap_default.h` stores the stock DK6064 Layers 0 and 1 in a compact `static const uint16_t s_dk6064_default_layers[2][MATRIX_ROWS][MATRIX_COLS]` table (`300 B`, `584 B` smaller than a procedural fill function) with v6 `MO(1)` (`0x5221`), `QK_BOOT` (`0x7C00`), and the shared MTKB60BLE `USER00..18` custom keycodes at the stock Fn positions; Layers 2..4 fill with `0x0001U` (`KC_TRANSPARENT`).
- `vial/dk6064.vial.json` defines the 5×15 DK6064 physical layout and the 4 layout controls of `1.0.3_cfw` (`Split Backspace`, `ISO Enter`, `Row 4 (Left & Right Shift)` with 5 choices, `Row 5 (Space & Bottom Row)` with 4 choices; packing in [protocols.md](../protocols.md)), USB `0x45D4:0x0111`, `lighting: "none"`, and the shared `USER00..18` custom keycodes.
- `via/dk6064.via-v3.json` is the VIA V3 definition for usevia.app. `make` regenerates it from the Vial JSON; `test_vial_json.py` fails when it is stale.
- Boot keys (`hal/bootloader.c`): row `PA1` driven LOW with `PB4` (`ESC`) or `PB10` (`9`) pulled up and sampled; LOW on either enters TinyUF2.
- Boot CRC (`hal/image_check`) is kept: the stamp at offsets `0x1C`/`0x20` is written by `stamp_image.py`, and an image that fails the check jumps to TinyUF2.
