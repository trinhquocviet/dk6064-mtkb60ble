#ifndef BOARD_DK6064_H
#define BOARD_DK6064_H

#include <stdint.h>

/* Memory & TinyUF2 constants */
#define DK6064_APP_VTOR            0x08010000UL
#define DK6064_NV_FLASH_SECTOR     3U
#define DK6064_NV_FLASH_BASE       0x0800C000UL
#define DK6064_NV_FLASH_SIZE       0x00004000UL /* 16 KB Sector 3 */
#define DK6064_UF2_MAGIC_ADDR      0x2000FFFCUL
#define DK6064_UF2_MAGIC_VAL       0xF01669EFUL

/* Clock frequencies */
#define DK6064_HSE_HZ              16000000UL
#define DK6064_HSI_HZ              16000000UL
#define DK6064_USB_SYSCLK_HZ       48000000UL
#define DK6064_USB_APB1_HZ         24000000UL
#define DK6064_USB_APB2_HZ         48000000UL
#define DK6064_BLE_SYSCLK_HZ       16000000UL
#define DK6064_BLE_APB1_HZ         16000000UL
#define DK6064_BLE_APB2_HZ         16000000UL
#define DK6064_UART_BAUD           115200UL

/* Matrix geometry */
#define MATRIX_ROWS                5U
#define MATRIX_COLS                15U
#define KEYMAP_LAYERS              5U
#define DEBOUNCE_MS                5U

/* GPIO Port IDs (matches STM32 GPIOA..GPIOH spacing of 0x400) */
#define PORT_A  0U
#define PORT_B  1U
#define PORT_C  2U
#define PORT_D  3U
#define PORT_E  4U
#define PORT_H  7U

#define PIN_DEF(port, pin) ((uint8_t)(((port) << 4) | ((pin) & 0x0FU)))
#define PIN_PORT(p)        ((uint8_t)((p) >> 4))
#define PIN_NUM(p)         ((uint8_t)((p) & 0x0FU))

/* Verified Matrix Pins (COL2ROW) */
#define ROW_PIN_0  PIN_DEF(PORT_A, 1)
#define ROW_PIN_1  PIN_DEF(PORT_A, 2)
#define ROW_PIN_2  PIN_DEF(PORT_A, 3)
#define ROW_PIN_3  PIN_DEF(PORT_A, 5)
#define ROW_PIN_4  PIN_DEF(PORT_A, 4)

#define COL_PIN_0  PIN_DEF(PORT_B, 4)
#define COL_PIN_1  PIN_DEF(PORT_C, 4)
#define COL_PIN_2  PIN_DEF(PORT_C, 5)
#define COL_PIN_3  PIN_DEF(PORT_B, 1)
#define COL_PIN_4  PIN_DEF(PORT_A, 7)
#define COL_PIN_5  PIN_DEF(PORT_C, 9)
#define COL_PIN_6  PIN_DEF(PORT_B, 2)
#define COL_PIN_7  PIN_DEF(PORT_B, 10)
#define COL_PIN_8  PIN_DEF(PORT_B, 12)
#define COL_PIN_9  PIN_DEF(PORT_B, 13)
#define COL_PIN_10 PIN_DEF(PORT_B, 14)
#define COL_PIN_11 PIN_DEF(PORT_B, 15)
#define COL_PIN_12 PIN_DEF(PORT_C, 6)
#define COL_PIN_13 PIN_DEF(PORT_C, 7)
#define COL_PIN_14 PIN_DEF(PORT_C, 8)

/* Wireless / USB / LED Control Pins */
#define PIN_UART_TX       PIN_DEF(PORT_A, 9)   /* USART1_TX AF7 */
#define PIN_UART_RX       PIN_DEF(PORT_A, 10)  /* USART1_RX AF7 */
#define PIN_USB_DM        PIN_DEF(PORT_A, 11)  /* OTG_FS_DM AF10 */
#define PIN_USB_DP        PIN_DEF(PORT_A, 12)  /* OTG_FS_DP AF10 */
#define PIN_BLE_WK        PIN_DEF(PORT_A, 15)  /* WK_PIN: HIGH=BLE awake, LOW=USB/BLE sleep */
#define PIN_USB_VBUS_DET  PIN_DEF(PORT_C, 14)  /* HIGH=USB plugged, LOW=battery (NO LSE!) */

#define PIN_LED_POWER     PIN_DEF(PORT_C, 3)   /* Active LOW (ESC) */
#define PIN_LED_MODE      PIN_DEF(PORT_B, 7)   /* Active LOW (LCTRL / Mode) */
#define PIN_LED_CAPS      PIN_DEF(PORT_B, 5)   /* Active LOW (Caps Lock) */
#define PIN_HAPTIC_BL     PIN_DEF(PORT_A, 8)   /* Keep LOW/Analog unless used */

/* USB Identity */
#include "version.h"
#define DK6064_USB_VID    0x45D4U
#define DK6064_USB_PID    0x0111U
#define DK6064_USB_BCD    FW_USB_BCD

/* LED Behavior Flags (nv_config.led_flags) */
#define LED_FLAG_BLE_WAKE_BLINK   (1U << 0) /* Brief 120ms pulse on wake/mode switch in BLE */
#define LED_FLAG_BLE_CAPS_ALLOWED (1U << 1) /* Allow Caps LED in BLE while awake */
#define LED_FLAG_USB_LEDS         (1U << 2) /* Power/Mode LEDs active in USB mode */
#define LED_FLAGS_DEFAULT         (LED_FLAG_BLE_WAKE_BLINK | LED_FLAG_BLE_CAPS_ALLOWED | LED_FLAG_USB_LEDS)

#endif /* BOARD_DK6064_H */
