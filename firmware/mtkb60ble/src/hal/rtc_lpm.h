#ifndef HAL_RTC_LPM_H
#define HAL_RTC_LPM_H

#include <stdbool.h>
#include <stdint.h>

#define WAKE_SRC_NONE  0U
#define WAKE_SRC_KEY   (1U << 0)
#define WAKE_SRC_USB   (1U << 1)
#define WAKE_SRC_RTC   (1U << 2)
#define WAKE_SRC_UART  (1U << 3)

void rtc_lpm_init(void);
uint32_t rtc_lpm_row_mask_to_exti(uint8_t row_mask);
uint32_t lpm_enter_stop(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake);
uint32_t lpm_enter_stop_masked(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake,
                               uint8_t row_mask, uint16_t col_mask);

#endif /* HAL_RTC_LPM_H */
