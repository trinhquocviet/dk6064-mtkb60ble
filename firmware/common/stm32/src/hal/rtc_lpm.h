#ifndef HAL_RTC_LPM_H
#define HAL_RTC_LPM_H

#include <stdbool.h>
#include <stdint.h>

#define WAKE_SRC_NONE 0U
#define WAKE_SRC_KEY  (1U << 0U)
#define WAKE_SRC_USB  (1U << 1U)
#define WAKE_SRC_RTC  (1U << 2U)
#define WAKE_SRC_UART (1U << 3U)

#define LIGHT_STOP_VBUS_POLL_SEC 2U

uint32_t rtc_lpm_row_mask_to_exti(uint8_t row_mask);
uint16_t rtc_lpm_calc_prediv_s(uint32_t lsi_hz);
bool rtc_lpm_needs_bdrst(uint32_t bdcr);
uint32_t rtc_lpm_calc_tim5_clk_hz(uint32_t sysclk_hz, uint32_t ppre1_bits);
bool rtc_lpm_calc_lsi_from_capture(uint32_t tim_clk_hz, uint32_t cap1, uint32_t cap2, uint32_t *lsi_out);
uint16_t rtc_lpm_calc_stop_ms_reload(uint32_t lsi_hz, uint16_t wakeup_ms);
uint32_t rtc_lpm_path_a_next_remaining(
    uint32_t remaining,
    uint16_t slice,
    uint32_t wake_flags,
    bool arm_rtc,
    bool *done_rtc
);
uint32_t rtc_lpm_calc_elapsed_ms(
    uint32_t dr0,
    uint32_t tr0,
    uint32_t ssr0,
    uint32_t dr1,
    uint32_t tr1,
    uint32_t ssr1,
    uint16_t prediv_s
);
bool rtc_lpm_stop_masked_needs_rtc(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake);
bool rtc_lpm_path_a_route_pa10(bool rtc_armed);
bool rtc_lpm_can_enter_stop(bool need_rtc, bool rtc_armed, uint8_t row_mask);
uint32_t rtc_lpm_precheck_pins(
    bool vbus_expected_high,
    bool vbus_is_high,
    uint8_t row_mask,
    bool masked_row_high
);

void rtc_lpm_init(void);
uint32_t rtc_lpm_calibrate_lsi(void);
uint32_t rtc_lpm_get_lsi_hz(void);
bool rtc_lpm_is_ready(void);
bool rtc_lpm_poll_recovery(void);
uint32_t rtc_lpm_get_last_elapsed_ms(void);
void rtc_lpm_set_usb_wkup_exti(bool enable);
bool rtc_lpm_take_usb_wkup(void);

uint32_t lpm_enter_stop_masked_vbus(
    bool arm_rtc_wakeup,
    uint16_t wakeup_sec,
    bool arm_uart_rx_wake,
    bool vbus_expected_high,
    uint8_t row_mask,
    uint16_t col_mask
);
uint32_t lpm_enter_stop_masked(
    bool arm_rtc_wakeup,
    uint16_t wakeup_sec,
    bool arm_uart_rx_wake,
    uint8_t row_mask,
    uint16_t col_mask
);
uint32_t lpm_enter_stop_ms_vbus(
    uint16_t wakeup_ms,
    bool vbus_expected_high,
    uint8_t row_mask,
    uint16_t col_mask
);
uint32_t lpm_enter_stop_ms(uint16_t wakeup_ms, uint8_t row_mask, uint16_t col_mask);
uint32_t lpm_enter_usb_suspend_stop(void);
uint32_t lpm_enter_stop(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake);

#ifdef HOST_TEST
void rtc_lpm_test_reset(void);
void rtc_lpm_test_set_wake_result(uint32_t src);
void rtc_lpm_test_set_ready(bool ready);
void rtc_lpm_test_set_elapsed_ms(uint32_t ms);
void rtc_lpm_test_set_precheck(bool vbus_mismatch, bool row_high);
bool rtc_lpm_test_last_clock_restored(void);
uint32_t rtc_lpm_test_get_stop_calls(void);
void rtc_lpm_test_get_last_params(
    bool *arm_rtc,
    uint16_t *sec,
    bool *uart_wake,
    uint8_t *rm,
    uint16_t *cm,
    uint16_t *ms_out
);
bool rtc_lpm_test_get_last_vbus_high(void);
bool rtc_lpm_test_usb_wkup_exti_enabled(void);
void rtc_lpm_test_set_usb_wkup(bool pending);
#endif

#endif
