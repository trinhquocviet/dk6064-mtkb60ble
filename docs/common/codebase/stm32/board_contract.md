# `firmware/common/stm32/src/board_common.h`, `tusb_config.h` and the `board.h` contract

## Purpose
`board_common.h` holds the board-independent constants (pin packing, `VREFINT` calibration address, firmware version and `bcdDevice` derivation, Vial/VIA protocol versions). `tusb_config.h` is the TinyUSB device configuration for STM32F4. Every board supplies its own `board.h` (found through `-I`), which includes `board_common.h` after the `FW_VERSION_*` defaults.

## Data Structures & Constants
| Symbol | Value / Expression | Purpose / Constraints |
| --- | --- | --- |
| `PIN_PORT_A`, `PIN_PORT_B`, `PIN_PORT_C`, `PIN_PORT_D`, `PIN_PORT_H` | `0U`, `1U`, `2U`, `4U`, `3U` | GPIO port index encodings |
| `PIN_MAKE`, `PIN_PORT`, `PIN_NUM`, `PA`, `PB`, `PC`, `PD`, `PH` | Pin packing macros | Pack `(port << 4) \| pin` and extract port/pin nibble |
| `VREFINT_CAL_ADDR`, `VREFINT_CAL_DEFAULT` | `0x1FFF7A2AUL`, `1527U` | STM32F401 factory `VREFINT` calibration address and fallback |
| `FW_VERSION_U32`, `USB_BCD_DEVICE` | `(major<<16)\|(minor<<8)\|patch`, `0x9000 \| major<<8 \| minor<<4 \| patch` | Need `FW_VERSION_MAJOR/MINOR/PATCH` (each `0..15`, `_Static_assert`) defined by `board.h` before the include |
| `VIAL_PROTOCOL_VER`, `VIA_PROTO_VIAL_MODE`, `VIA_PROTO_VIA_MODE` | `6UL`, `0x0009U`, `0x000DU` | Vial v6 and VIA protocol words |
| `ENABLE_VIAL`, `ENABLE_VIA` | `1` / `0` (default) or `0` / `1` | Mutually exclusive build-time configurator flags set in `firmware/common/stm32/config.mk` (`ENABLE_VIAL + ENABLE_VIA == 1` enforced by both Make and `#if` preprocessor guard) |
| `CFG_TUSB_MCU`, `CFG_TUSB_OS`, `CFG_TUSB_RHPORT0_MODE`, `CFG_TUSB_MEM_SECTION`, `CFG_TUSB_MEM_ALIGN` | `OPT_MCU_STM32F4`, `OPT_OS_NONE`, `OPT_MODE_DEVICE`, 4-byte align | TinyUSB bare-metal STM32F4 device mode |
| `CFG_TUD_ENABLED`, `CFG_TUD_ENDPOINT0_SIZE`, `CFG_TUD_VBUS_SENSE`, `CFG_TUD_HID`, `CFG_TUD_HID_EP_BUFSIZE`, `CFG_TUD_CDC`, `CFG_TUD_MSC`, `CFG_TUD_MIDI`, `CFG_TUD_VENDOR` | `1`, `64`, `0`, `2`, `32`, `0`, `0`, `0`, `0` | TinyUSB HID-only endpoints |

## Public Functions
None (header definitions only).

## Board contract (what a new `board.h` must define)
| Group | Macros |
| --- | --- |
| Geometry | `MATRIX_ROWS`, `MATRIX_COLS`, `KEYMAP_LAYERS` (matrix code assumes `5` rows and `15` columns) |
| Matrix pins | `PIN_ROW_0..PIN_ROW_4`, `PIN_COL_0..PIN_COL_14` |
| Radio link and power pins | `PIN_UART_TX`, `PIN_UART_RX`, `PIN_WK_PIN`, `PIN_VBUS_DET`, `PIN_HSE_IN`, `PIN_HSE_OUT` |
| Analog sweep | `BOARD_UNUSED_PINS` (comma-separated `PA(n)`..`PC(n)` list) |
| STOP wiring (`rtc_lpm.c`) | `BOARD_VBUS_EXTI_MUXED`, `BOARD_IMR_VBUS_LINE`, `BOARD_IMR_VBUS_UART_ALL`, `BOARD_PR_VBUS_UART_ALL`, `BOARD_IMR_UART_LINE(armed)`, `BOARD_ROW_MASK_TO_EXTI(m)` (see `hal_rtc_lpm.md`) |
| Radio wake | `BOARD_WK_PULSE` (`0` level method on MTKB60BLE, `1` pulse on DK6064; consumed by `uart_ble`) |
| USB strings | `BOARD_USB_MANUFACTURER`, `BOARD_USB_PRODUCT`, `BOARD_USB_SERIAL`, `BOARD_USB_HID_NAME`, `BOARD_USB_RAW_HID_NAME` |
| NV | optional `NV_MAGIC` override (default `0x4D543630UL`, `"MT60"`) |
| Flash and boot | `APP_FLASH_BASE`, `APP_FLASH_MAX_LEN`, `NV_FLASH_BASE`, `NV_FLASH_SIZE`, `NV_FLASH_SECTOR`, `BOOT_RAM_MAGIC_ADDR`, `BOOT_RAM_MAGIC_UF2`, `BOOT_RAM_MAGIC_APP`, `BOOT_STACK_MAX_ADDR` (used by the board-owned `hal/bootloader.c`; `APP_FLASH_BASE`/`APP_FLASH_MAX_LEN` also by shared `image_check`, `startup`, `main`) |
| Unlock | `UNLOCK_ROW_0`, `UNLOCK_COL_0`, `UNLOCK_ROW_1`, `UNLOCK_COL_1`, `SPACE_ROW`, `SPACE_COLS_MASK`, `KEY_U_ROW`, `KEY_U_COL` |
| Version and USB (Semantic Versioning per board: MAJOR stays `2`, MINOR for features, PATCH for fixes) | `FW_VERSION_MAJOR/MINOR/PATCH` defaults, then `#include "board_common.h"`, `#include "protocol/usb_id.h"`, `USB_VID`, `USB_PID` |
| Battery and power defaults | `BATT_LOW_MV_DEFAULT`, `BATT_CRIT_MV_DEFAULT`, `BATT_HYST_MV`, `KEEP_AWAKE_NO_PROGRESS_MS`, `STUCK_KEY_TIMEOUT_MS`, `STUCK_ROW_POLL_MS`, `LIGHT_STOP_MS_DEFAULT`, `DEEP_SLEEP_SEC_DEFAULT`, `BLE_WAKE_MS_DEFAULT` |
| LEDs | `PIN_LED_ESC`, `PIN_LED_CAPS` (active LOW, used by shared `keyboard/led.c`) |

Board-owned source files (each board supplies them): `hal/bootloader.c`, `keyboard/keymap_default.h`, generated `protocol/vial_def.h` and `protocol/usb_id.h`, linker script, Vial JSON. `firmware/common/stm32/Makefile` validates this contract independently via `arm-check` and `tests/test_common_stm32.c` against `tests/mock_board/`.
