#ifndef BOARD_COMMON_TEST_H
#define BOARD_COMMON_TEST_H

#include <stdint.h>

#ifndef FW_VERSION_MAJOR
#define FW_VERSION_MAJOR 2U
#endif
#ifndef FW_VERSION_MINOR
#define FW_VERSION_MINOR 0U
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
#define PIN_ROW_3 PA(4U)
#define PIN_ROW_4 PA(5U)

#define PIN_COL_0  PC(13U)
#define PIN_COL_1  PC(14U)
#define PIN_COL_2  PB(4U)
#define PIN_COL_3  PB(9U)
#define PIN_COL_4  PC(7U)
#define PIN_COL_5  PC(8U)
#define PIN_COL_6  PB(15U)
#define PIN_COL_7  PB(14U)
#define PIN_COL_8  PB(6U)
#define PIN_COL_9  PC(4U)
#define PIN_COL_10 PC(5U)
#define PIN_COL_11 PB(1U)
#define PIN_COL_12 PB(2U)
#define PIN_COL_13 PB(10U)
#define PIN_COL_14 PC(6U)

#define PIN_UART_TX   PA(9U)
#define PIN_UART_RX   PA(10U)
#define PIN_USB_DM    PA(11U)
#define PIN_USB_DP    PA(12U)
#define PIN_SWDIO     PA(13U)
#define PIN_SWCLK     PA(14U)
#define PIN_WK_PIN    PA(15U)
#define PIN_LED_ESC   PC(11U)
#define PIN_LED_CAPS  PB(8U)
#define PIN_HSE_IN    PH(0U)
#define PIN_HSE_OUT   PH(1U)

#define BOARD_UNUSED_PINS \
    PA(0U), PA(6U), PA(7U), PA(8U), PA(11U), PA(12U), \
    PB(0U), PB(3U), PB(5U), PB(7U), PB(11U), PB(12U), PB(13U), \
    PC(0U), PC(1U), PC(2U), PC(3U), PC(9U), PC(12U), PC(15U)

#ifndef TEST_PULSE_BOARD
#define TEST_PULSE_BOARD 0
#endif

#if TEST_PULSE_BOARD
#define PIN_VBUS_DET  PC(14U)
#define BOARD_VBUS_EXTI_MUXED 0
#define BOARD_IMR_VBUS_LINE EXTI_IMR_MR14
#define BOARD_IMR_VBUS_UART_ALL (EXTI_IMR_MR10 | EXTI_IMR_MR14)
#define BOARD_PR_VBUS_UART_ALL (EXTI_PR_PR10 | EXTI_PR_PR14)
#define BOARD_IMR_UART_LINE(armed) ((armed) ? EXTI_IMR_MR10 : 0UL)
#define BOARD_ROW_MASK_TO_EXTI(m) (((uint32_t)((m) & 0x1FU)) << 1U)
#define BOARD_WK_PULSE 1
#define NV_MAGIC              0x54535432UL
#define NV_DEFAULT_LAYOUT_OPT 0x0015U
#else
#define PIN_VBUS_DET  PC(10U)
#define BOARD_VBUS_EXTI_MUXED 1
#define BOARD_IMR_VBUS_LINE EXTI_IMR_MR10
#define BOARD_IMR_VBUS_UART_ALL EXTI_IMR_MR10
#define BOARD_PR_VBUS_UART_ALL EXTI_PR_PR10
#define BOARD_IMR_UART_LINE(armed) 0UL
#define BOARD_ROW_MASK_TO_EXTI(m) (((uint32_t)((m) & 0x1FU)) << 1U)
#define BOARD_WK_PULSE 0
#define NV_DEFAULT_LAYOUT_OPT 0x0008U
#endif

#define APP_FLASH_BASE        0x08010000UL
#define APP_FLASH_MAX_LEN     0x00010000UL
#define NV_FLASH_BASE         0x0800C000UL
#define NV_FLASH_SIZE         0x00004000UL
#define NV_FLASH_SECTOR       3U

#define BOOT_RAM_MAGIC_ADDR   0x2000FC00UL
#define BOOT_RAM_MAGIC_UF2    0xC220B134UL
#define BOOT_RAM_MAGIC_APP    0xC903A520UL
#define BOOT_STACK_MAX_ADDR   0x2000FBF0UL

#define UNLOCK_ROW_0 0U
#define UNLOCK_COL_0 0U
#define UNLOCK_ROW_1 2U
#define UNLOCK_COL_1 13U

#define SPACE_ROW    4U
#define SPACE_COLS_MASK ((1U << 3U) | (1U << 7U) | (1U << 8U))
#define KEY_U_ROW    1U
#define KEY_U_COL    7U

#define USB_VID USB_VID_RELEASE
#define USB_PID USB_PID_RELEASE

#define BOARD_USB_MANUFACTURER "Common-Test"
#define BOARD_USB_PRODUCT       "CommonSTM32"
#define BOARD_USB_SERIAL        "vial:00000001"
#define BOARD_USB_HID_NAME      "CommonSTM32 Keyboard"
#define BOARD_USB_RAW_HID_NAME  "CommonSTM32 Raw HID"

#define BATT_LOW_MV_DEFAULT   3120U
#define BATT_CRIT_MV_DEFAULT  2950U
#define BATT_HYST_MV          40U

#define KEEP_AWAKE_NO_PROGRESS_MS 5000UL
#define STUCK_KEY_TIMEOUT_MS      600000UL
#define STUCK_ROW_POLL_MS         40U
#define LIGHT_STOP_MS_DEFAULT     50U
#define SLOW_IDLE_SEC_DEFAULT     60U
#define DEEP_SLEEP_SEC_DEFAULT    600U
#define BLE_WAKE_MS_DEFAULT       20U

#endif
