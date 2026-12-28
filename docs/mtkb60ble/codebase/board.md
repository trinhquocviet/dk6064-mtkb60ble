# `firmware/mtkb60ble/stm32/src/board.h` and `keyboard/keymap_default.h`

## Purpose
Central hardware pinout, flash/RAM boundary constants, USB VID/PID selection, Vial/VIA protocol constants, battery/sleep thresholds (`board.h`). Board-independent constants (pin packing, `VREFINT` address, version words, Vial/VIA protocol versions) and the TinyUSB configuration moved to `firmware/common/stm32/src/board_common.h` and `tusb_config.h` ([board_contract.md](../../common/codebase/stm32/board_contract.md), which also lists every macro a new `board.h` must define). `keymap_default.h` holds the MTKB60BLE default layer data (`populate_default_layers()`), included by shared `flash_store.c`.

## Data Structures & Constants
| Symbol | Value / Expression | Purpose / Constraints |
| --- | --- | --- |
| `MATRIX_ROWS`, `MATRIX_COLS`, `KEYMAP_LAYERS` | `5U`, `15U`, `5U` | `5x15` matrix geometry and `L0..L4` layer count |
| `PIN_ROW_0`, `PIN_ROW_1`, `PIN_ROW_2`, `PIN_ROW_3`, `PIN_ROW_4` | `PA1..PA5` | Matrix `COL2ROW` row pins (`EXTI1..5`) |
| `PIN_COL_0`, `PIN_COL_1`, `PIN_COL_2`, `PIN_COL_3`, `PIN_COL_4` | `PC13`, `PC14`, `PB4`, `PB9`, `PC7` | Matrix columns `c0..c4` |
| `PIN_COL_5`, `PIN_COL_6`, `PIN_COL_7`, `PIN_COL_8`, `PIN_COL_9` | `PC8`, `PB15`, `PB14`, `PB6`, `PC4` | Matrix columns `c5..c9` |
| `PIN_COL_10`, `PIN_COL_11`, `PIN_COL_12`, `PIN_COL_13`, `PIN_COL_14` | `PC5`, `PB1`, `PB2`, `PB10`, `PC6` | Matrix columns `c10..c14` |
| `BOARD_UNUSED_PINS` | `PA0/6/7/8/11/12`, `PB0/3/5/7/11/12/13`, `PC0/1/2/3/9/12/15` | Pins swept to analog by shared `gpio_set_unused_analog()` |
| `BOARD_VBUS_EXTI_MUXED`, `BOARD_IMR_VBUS_LINE`, `BOARD_IMR_VBUS_UART_ALL`, `BOARD_PR_VBUS_UART_ALL`, `BOARD_IMR_UART_LINE`, `BOARD_ROW_MASK_TO_EXTI` | `1`, `EXTI_IMR_MR10`, `EXTI_IMR_MR10`, `EXTI_PR_PR10`, `0UL`, `(m & 0x1F) << 1` | `EXTI10` shared by `PC10` VBUS and `PA10` UART RX (see `hal_rtc_lpm.md`) |
| `NV_DEFAULT_LAYOUT_OPT` | `0x0008` | Default Vial layout options: 2u Backspace, ANSI Enter, `2.25u LShift \| 1u + 1.75u + 1u`, 6.25u Space (same as the stock board) |
| `NV_MIGRATE_LAYOUT_OPT` | Function-like macro | Converts the five on/off options of `2.0.0..2.1.1` to the 4-control packing. The old default `0x0008` stays `0x0008` |
| `BOARD_WK_PULSE` | `0` | Level-method `WK_PIN` (radio awake while HIGH) |
| `BOARD_USB_MANUFACTURER`, `BOARD_USB_PRODUCT`, `BOARD_USB_SERIAL`, `BOARD_USB_HID_NAME`, `BOARD_USB_RAW_HID_NAME` | `MTKB60BLE-Rebuild`, `MTKB60BLE`, `vial:4d544b423630424c`, `MTKB60BLE Keyboard`, `MTKB60BLE Vial Raw HID` | USB string descriptors |
| `PIN_UART_TX`, `PIN_UART_RX`, `PIN_WK_PIN`, `PIN_VBUS_DET` | `PA9`, `PA10`, `PA15`, `PC10` | `USART1`, nRF sleep/wake, USB `VBUS` sense |
| `PIN_USB_DM`, `PIN_USB_DP`, `PIN_SWDIO`, `PIN_SWCLK` | `PA11`, `PA12`, `PA13`, `PA14` | USB FS D-/D+ and STM32 SWD debug pins |
| `PIN_LED_ESC`, `PIN_LED_CAPS`, `PIN_LED_MODE`, `PIN_RGB_DATA`, `PIN_UNUSED_C9`, `PIN_ADC_GND`, `PIN_HSE_IN`, `PIN_HSE_OUT` | `PC11`, `PB8`, `PA8`, `PA7`, `PC9`, `PB0`, `PH0`, `PH1` | LEDs (`PC11`/`PB8` active LOW), Analog-swept pins (`PA7`/`PA8`/`PC9`/`PB0`), 16 MHz HSE crystal |
| `APP_FLASH_BASE`, `APP_FLASH_MAX_LEN` | `0x08010000UL`, `0x00010000UL` | Sector 4 application origin and `64 KB` ceiling |
| `NV_FLASH_BASE`, `NV_FLASH_SIZE`, `NV_FLASH_SECTOR` | `0x0800C000UL`, `0x00004000UL`, `3U` | Sector 3 `16 KB` wear-levelled NV storage slot |
| `BOOT_RAM_MAGIC_ADDR`, `BOOT_RAM_MAGIC_UF2`, `BOOT_RAM_MAGIC_APP`, `BOOT_STACK_MAX_ADDR` | `0x2000FC00UL`, `0xC220B134UL`, `0xC903A520UL`, `0x2000FBF0UL` | PlumBootloader RAM handover and initial SP ceiling |
| `UNLOCK_ROW_0`, `UNLOCK_COL_0`, `UNLOCK_ROW_1`, `UNLOCK_COL_1` | `0U, 0U, 2U, 13U` | Vial firmware unlock matrix positions `(0,0) + (2,13)` |
| `SPACE_ROW`, `SPACE_COLS_MASK`, `KEY_U_ROW`, `KEY_U_COL` | `4U, (1<<3)\|(1<<7)\|(1<<8) = 0x0188U, 1U, 7U` | Soft-Lock unlock combo (`U` + Space at any of `(4,3)`, `(4,7)`, `(4,8)`, `AUD-158`; physical column not yet confirmed). `(4,6)` is not a Space position. |
| `FW_VERSION_MAJOR`, `FW_VERSION_MINOR`, `FW_VERSION_PATCH` (`FW_VERSION_U32`, `USB_BCD_DEVICE` come from `board_common.h`) | `2.2.0` default, `0x9220U` | Firmware version and USB `bcdDevice` (`0x9000 \| major<<8 \| minor<<4 \| patch`). Each field `0..15` (`_Static_assert`). Override with `make FW_VERSION=x.y.z`; CI passes the version from the `mtkb60ble-x.y.z[_cfw]` tag |
| `USB_VID_RELEASE`, `USB_PID_RELEASE`, `USB_VID_BRINGUP`, `USB_PID_BRINGUP`, `USB_VID`, `USB_PID` | `0x1915:0x520B` / `0x1915:0x520B` | Release VID/PID comes from generated `src/protocol/usb_id.h` (single source: `vial/mtkb60ble.vial.json` `vendorId`/`productId`); bring-up pair fixed for `-DUSE_STOCK_VID_PID`. See *Changing the USB VID/PID* below. |
| `BATT_LOW_MV_DEFAULT`, `BATT_CRIT_MV_DEFAULT`, `BATT_HYST_MV` | `3120U`, `2950U`, `40U` | Default `VREFINT` LDO-dropout empty anchor thresholds & hysteresis |
| `KEEP_AWAKE_NO_PROGRESS_MS`, `STUCK_KEY_TIMEOUT_MS`, `STUCK_ROW_POLL_MS`, `LIGHT_STOP_MS_DEFAULT`, `SLOW_IDLE_SEC_DEFAULT`, `DEEP_SLEEP_SEC_DEFAULT`, `BLE_WAKE_MS_DEFAULT` | `5000UL`, `600000UL`, `40U`, `50U`, `60U`, `600U`, `20U` | Power-manager watchdog, `10 min` stuck-key rule, and 3-stage sleep timing defaults |

## Public Functions
None (header definitions only).

## Hardware Registers & Notes
- `PC14` is matrix column `c1`: LSE must never be enabled.
- `PB0` (`ADC1_IN8`) is hard-tied to GND on PCB; `VREFINT_CAL_ADDR` (`0x1FFF7A2A`) provides factory calibration for `ADC1_IN17`.

## Changing the USB VID/PID
- Current release ID is the stock `0x1915:0x520B` (same pair as the bring-up build) so hosts and configurators match the keyboard out of the box. Earlier builds used the pid.codes Test PID `0x1209:0x0001`.
- Single source of truth: `firmware/mtkb60ble/stm32/vial/mtkb60ble.vial.json` keys `vendorId` / `productId` (hex strings, `0x0001..0xFFFF`).
- `scripts/gen_vial_def.py --usb-id-header` validates them and emits gitignored `src/protocol/usb_id.h` (`USB_VID_RELEASE`, `USB_PID_RELEASE`), included by `board.h`; every firmware object depends on the generated headers, so editing the JSON triggers a full rebuild.
- `scripts/kbd/boards.py` reads the same JSON (`load_vid_pid`), so `scripts/kbdctl.py` follows automatically.
- To switch (e.g. after a pid.codes allocation): edit the two JSON values, then `make -C firmware/mtkb60ble/stm32 clean all test`. Nothing else changes; `tests/test_vial_json.py` checks generated `usb_id.h` matches the JSON.
