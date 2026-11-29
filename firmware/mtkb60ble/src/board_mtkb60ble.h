#ifndef BOARD_MTKB60BLE_H
#define BOARD_MTKB60BLE_H

#include <stdint.h>
#include "version.h"

/* Memory & Plum UF2 Bootloader 0.0.1 constants */
#define MTKB60BLE_APP_VTOR            0x08010000UL
#define MTKB60BLE_NV_FLASH_SECTOR     3U
#define MTKB60BLE_NV_FLASH_BASE       0x0800C000UL
#define MTKB60BLE_NV_FLASH_SIZE       0x00004000UL /* 16 KB Sector 3 */
#define MTKB60BLE_RAM_TOP             0x2000FBF0UL /* _estack; 0x2000FC00.. reserved for PlumBootloader */
#define MTKB60BLE_UF2_MAGIC_ADDR      0x2000FC00UL
#define MTKB60BLE_UF2_MAGIC_VAL       0xC220B134UL

/* Clock frequencies */
#define MTKB60BLE_HSE_HZ              16000000UL
#define MTKB60BLE_HSI_HZ              16000000UL
#define MTKB60BLE_USB_SYSCLK_HZ       48000000UL
#define MTKB60BLE_USB_APB1_HZ         24000000UL
#define MTKB60BLE_USB_APB2_HZ         48000000UL
#define MTKB60BLE_BLE_SYSCLK_HZ       16000000UL
#define MTKB60BLE_BLE_APB1_HZ         16000000UL
#define MTKB60BLE_BLE_APB2_HZ         16000000UL
#define MTKB60BLE_UART_BAUD           115200UL

/* Matrix geometry */
#define MATRIX_ROWS                   5U
#define MATRIX_COLS                   15U
#define KEYMAP_LAYERS                 5U
#define DEBOUNCE_MS                   5U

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

/* Verified Matrix Pins (COL2ROW); NOTE: r3=PA4, r4=PA5 (swapped vs DK6064) */
#define ROW_PIN_0  PIN_DEF(PORT_A, 1)
#define ROW_PIN_1  PIN_DEF(PORT_A, 2)
#define ROW_PIN_2  PIN_DEF(PORT_A, 3)
#define ROW_PIN_3  PIN_DEF(PORT_A, 4)
#define ROW_PIN_4  PIN_DEF(PORT_A, 5)

#define COL_PIN_0  PIN_DEF(PORT_C, 13)
#define COL_PIN_1  PIN_DEF(PORT_C, 14)
#define COL_PIN_2  PIN_DEF(PORT_B, 4)
#define COL_PIN_3  PIN_DEF(PORT_B, 9)
#define COL_PIN_4  PIN_DEF(PORT_C, 7)
#define COL_PIN_5  PIN_DEF(PORT_C, 8)
#define COL_PIN_6  PIN_DEF(PORT_B, 15)
#define COL_PIN_7  PIN_DEF(PORT_B, 14)
#define COL_PIN_8  PIN_DEF(PORT_B, 6)
#define COL_PIN_9  PIN_DEF(PORT_C, 4)
#define COL_PIN_10 PIN_DEF(PORT_C, 5)
#define COL_PIN_11 PIN_DEF(PORT_B, 1)
#define COL_PIN_12 PIN_DEF(PORT_B, 2)
#define COL_PIN_13 PIN_DEF(PORT_B, 10)
#define COL_PIN_14 PIN_DEF(PORT_C, 6)

/* Wireless / USB / LED / Battery Control Pins */
#define PIN_UART_TX       PIN_DEF(PORT_A, 9)   /* USART1_TX AF7 */
#define PIN_UART_RX       PIN_DEF(PORT_A, 10)  /* USART1_RX AF7 (shares EXTI10 with PC10) */
#define PIN_USB_DM        PIN_DEF(PORT_A, 11)  /* OTG_FS_DM AF10 */
#define PIN_USB_DP        PIN_DEF(PORT_A, 12)  /* OTG_FS_DP AF10 */
#define PIN_BLE_WK        PIN_DEF(PORT_A, 15)  /* WK_PIN: HIGH=BLE awake, LOW=sleep */
#define PIN_USB_VBUS_DET  PIN_DEF(PORT_C, 10)  /* HIGH=USB plugged, LOW=battery (shares EXTI10) */

/* 3 discrete LEDs [VERIFIED LED test 2026-11-28]: ESC = PC11, Caps Lock = PB8 (STM32);
 * LCTRL LED is driven by the nRF51822 module (blinks while advertising, also on stock). PA8 drives no
 * visible LED. No RGB on PA7. */
#define PIN_LED_POWER     PIN_DEF(PORT_C, 11)  /* Active LOW = ESC LED [VERIFIED 2026-11-28 LED test] */
#define PIN_LED_MODE      PIN_DEF(PORT_A, 8)   /* Active LOW; drives no visible LED [VERIFIED 2026-11-28] (stock mode LED pin) */
#define PIN_LED_CAPS      PIN_DEF(PORT_B, 8)   /* Active LOW = Caps Lock LED [VERIFIED 2026-11-28 LED test] */
#define PIN_LED_PRIMARY   PIN_LED_POWER        /* ESC LED */

#define PIN_BATT_ADC                  PIN_DEF(PORT_B, 0) /* ADC1_IN8 Analog */
#define BATT_ADC_CHANNEL              8U
#define BATT_VREF_CHANNEL             17U
#define STM32F401_VREFINT_CAL_ADDR    0x1FFF7A2AUL
#define STM32F401_VREFINT_CAL_MV      3300UL
#define STM32F401_VREFINT_CAL_FALLBACK 1501U
/* Battery sense (2026-11-28): PB0 is hard-tied to GND on this PCB (no divider; TP4056 charger), so
 * the battery voltage cannot be measured. Low battery is detected from VDDA (VREFINT) instead: once the
 * LiPo falls below ~3.4 V the 3.3 V LDO drops out and VDDA follows the battery down.
 * Reported to the host over BLE as a coarse level (FD 0D <pct> 00 FF):
 *   VDDA >= BATT_LOW_MV  -> BATT_LEVEL_OK   (100 %)
 *   VDDA <  BATT_LOW_MV  -> BATT_LEVEL_LOW  (15 %, host shows low-battery warning)
 *   VDDA <  BATT_CRIT_MV -> BATT_LEVEL_CRIT (5 %)
 * Recovery needs +BATT_HYST_MV above the threshold (no flapping).
 */
#define BATT_LOW_MV                   3250U
#define BATT_CRIT_MV                  3100U
#define BATT_HYST_MV                  40U
#define BATT_LEVEL_OK                 100U
#define BATT_LEVEL_LOW                15U
#define BATT_LEVEL_CRIT               5U

/* USB Identity */
#define MTKB60BLE_USB_VID             0x1915U
#define MTKB60BLE_USB_PID             0x520BU
#define MTKB60BLE_USB_BCD             FW_USB_BCD

/* LED Behavior Flags (nv_config.led_flags) */
#define LED_FLAG_BLE_WAKE_BLINK       (1U << 0) /* Brief 120ms pulse on wake/mode switch in BLE */
#define LED_FLAG_BLE_CAPS_ALLOWED     (1U << 1) /* Allow Caps LED in BLE while awake */
#define LED_FLAG_USB_LEDS             (1U << 2) /* Power/Mode LEDs active in USB mode */
#define LED_FLAGS_DEFAULT             (LED_FLAG_BLE_WAKE_BLINK | LED_FLAG_BLE_CAPS_ALLOWED | LED_FLAG_USB_LEDS)

#endif /* BOARD_MTKB60BLE_H */
