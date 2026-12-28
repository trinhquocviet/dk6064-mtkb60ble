#ifndef BOARD_DK6064_H
#define BOARD_DK6064_H

#include <stdint.h>

#ifndef FW_VERSION_MAJOR
#define FW_VERSION_MAJOR 2U
#endif
#ifndef FW_VERSION_MINOR
#define FW_VERSION_MINOR 1U
#endif
#ifndef FW_VERSION_PATCH
#define FW_VERSION_PATCH 0U
#endif
#include "board_common.h"
#include "protocol/usb_id.h"

#define MATRIX_ROWS 5U
#define MATRIX_COLS 15U
#define KEYMAP_LAYERS 5U

#define PIN_ROW_0 PA(1U)
#define PIN_ROW_1 PA(2U)
#define PIN_ROW_2 PA(3U)
#define PIN_ROW_3 PA(5U)
#define PIN_ROW_4 PA(4U)

#define PIN_COL_0  PB(4U)
#define PIN_COL_1  PC(4U)
#define PIN_COL_2  PC(5U)
#define PIN_COL_3  PB(1U)
#define PIN_COL_4  PA(7U)
#define PIN_COL_5  PC(9U)
#define PIN_COL_6  PB(2U)
#define PIN_COL_7  PB(10U)
#define PIN_COL_8  PB(12U)
#define PIN_COL_9  PB(13U)
#define PIN_COL_10 PB(14U)
#define PIN_COL_11 PB(15U)
#define PIN_COL_12 PC(6U)
#define PIN_COL_13 PC(7U)
#define PIN_COL_14 PC(8U)

#define PIN_UART_TX   PA(9U)
#define PIN_UART_RX   PA(10U)
#define PIN_USB_DM    PA(11U)
#define PIN_USB_DP    PA(12U)
#define PIN_SWDIO     PA(13U)
#define PIN_SWCLK     PA(14U)
#define PIN_WK_PIN    PA(15U)
#define PIN_VBUS_DET  PC(14U)
#define PIN_LED_ESC   PC(3U)
#define PIN_LED_CAPS  PB(5U)
#define PIN_HSE_IN    PH(0U)
#define PIN_HSE_OUT   PH(1U)

#define BOARD_UNUSED_PINS \
    PA(0U), PA(6U), PA(8U), PA(11U), PA(12U), \
    PB(0U), PB(3U), PB(6U), PB(7U), PB(8U), PB(9U), PB(11U), \
    PC(0U), PC(1U), PC(2U), PC(10U), PC(11U), PC(12U), PC(13U), PC(15U)

#define BOARD_VBUS_EXTI_MUXED 0
#define BOARD_IMR_VBUS_LINE EXTI_IMR_MR14
#define BOARD_IMR_VBUS_UART_ALL (EXTI_IMR_MR10 | EXTI_IMR_MR14)
#define BOARD_PR_VBUS_UART_ALL (EXTI_PR_PR10 | EXTI_PR_PR14)
#define BOARD_IMR_UART_LINE(armed) ((armed) ? EXTI_IMR_MR10 : 0UL)
#define BOARD_ROW_MASK_TO_EXTI(m) \
    ((((uint32_t)(m) & 0x07U) << 1U) | (((uint32_t)(m) & 0x08U) << 2U) | ((uint32_t)(m) & 0x10U))
#define BOARD_WK_PULSE 1


#define APP_FLASH_BASE        0x08010000UL
#define APP_FLASH_MAX_LEN     0x00010000UL
#define NV_FLASH_BASE         0x0800C000UL
#define NV_FLASH_SIZE         0x00004000UL
#define NV_FLASH_SECTOR       3U

#define BOOT_RAM_MAGIC_ADDR   0x2000FFFCUL
#define BOOT_RAM_MAGIC_UF2    0xF01669EFUL
#define BOOT_STACK_MAX_ADDR   0x2000FFF0UL

#define NV_MAGIC              0x444B3632UL
#define NV_DEFAULT_LAYOUT_OPT 0x004FU
#define NV_MIGRATE_LAYOUT_OPT(old) \
    ((((old) & 0x18U) << 2U) | ((((old) & 0x02U) != 0U ? 4U : 3U) << 2U) | (((old) & 0x04U) >> 1U) | ((old) & 0x01U))

#define UNLOCK_ROW_0 0U
#define UNLOCK_COL_0 0U
#define UNLOCK_ROW_1 2U
#define UNLOCK_COL_1 13U

#define SPACE_ROW    4U
#define SPACE_COLS_MASK ((1U << 4U) | (1U << 7U) | (1U << 8U))
#define KEY_U_ROW    1U
#define KEY_U_COL    7U

#define USB_VID USB_VID_RELEASE
#define USB_PID USB_PID_RELEASE

#define BOARD_USB_MANUFACTURER "DK6064-Custom"
#define BOARD_USB_PRODUCT       "DK6064"
#define BOARD_USB_SERIAL        "vial:f64c2b3c"
#define BOARD_USB_HID_NAME      "DK6064 Keyboard"
#define BOARD_USB_RAW_HID_NAME  "DK6064 Vial Raw HID"

#define BATT_LOW_MV_DEFAULT   3120U
#define BATT_CRIT_MV_DEFAULT  2950U
#define BATT_HYST_MV          40U

#ifndef KEEP_AWAKE_NO_PROGRESS_MS
#define KEEP_AWAKE_NO_PROGRESS_MS 5000UL
#endif
#ifndef STUCK_KEY_TIMEOUT_MS
#define STUCK_KEY_TIMEOUT_MS      600000UL
#endif
#ifndef STUCK_ROW_POLL_MS
#define STUCK_ROW_POLL_MS         40U
#endif
#ifndef LIGHT_STOP_MS_DEFAULT
#define LIGHT_STOP_MS_DEFAULT     50U
#endif
#ifndef SLOW_IDLE_SEC_DEFAULT
#define SLOW_IDLE_SEC_DEFAULT     60U
#endif
#ifndef DEEP_SLEEP_SEC_DEFAULT
#define DEEP_SLEEP_SEC_DEFAULT    600U
#endif
#ifndef BLE_WAKE_MS_DEFAULT
#define BLE_WAKE_MS_DEFAULT       20U
#endif

#endif
