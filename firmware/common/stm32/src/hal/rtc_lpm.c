#include "hal/rtc_lpm.h"
#include "board.h"
#include "hal/clock.h"
#include "hal/gpio.h"
#include "hal/uart_ble.h"
#include "keyboard/matrix.h"

uint32_t rtc_lpm_row_mask_to_exti(uint8_t row_mask) {
    return BOARD_ROW_MASK_TO_EXTI(row_mask);
}

uint16_t rtc_lpm_calc_prediv_s(uint32_t lsi_hz) {
    uint32_t div;

    if (lsi_hz < 17000UL || lsi_hz > 47000UL) {
        return 249U;
    }
    div = (lsi_hz + 64UL) / 128UL;
    if (div <= 1UL) {
        return 100U;
    }
    div -= 1UL;
    if (div < 100UL) {
        div = 100UL;
    } else if (div > 500UL) {
        div = 500UL;
    }
    return (uint16_t)div;
}

bool rtc_lpm_needs_bdrst(uint32_t bdcr) {
    uint32_t sel = (bdcr >> 8U) & 0x3UL;
    return (sel != 0UL) && (sel != 2UL);
}

uint32_t rtc_lpm_calc_tim5_clk_hz(uint32_t sysclk_hz, uint32_t ppre1_bits) {
    if (ppre1_bits <= 4UL) {
        return sysclk_hz;
    }
    if (ppre1_bits == 5UL) {
        return sysclk_hz >> 1U;
    }
    if (ppre1_bits == 6UL) {
        return sysclk_hz >> 2U;
    }
    return sysclk_hz >> 3U;
}

bool rtc_lpm_calc_lsi_from_capture(uint32_t tim_clk_hz, uint32_t cap1, uint32_t cap2, uint32_t *lsi_out) {
    uint32_t delta = cap2 - cap1;
    uint64_t calc;

    if (tim_clk_hz == 0UL || delta == 0UL || lsi_out == 0) {
        return false;
    }
    calc = ((uint64_t)tim_clk_hz * 8ULL) / (uint64_t)delta;
    if (calc < 17000ULL || calc > 47000ULL) {
        return false;
    }
    *lsi_out = (uint32_t)calc;
    return true;
}

uint16_t rtc_lpm_calc_stop_ms_reload(uint32_t lsi_hz, uint16_t wakeup_ms) {
    uint64_t ticks = ((uint64_t)lsi_hz * (uint64_t)wakeup_ms) / 16000ULL;

    if (ticks <= 1ULL) {
        return 1U;
    }
    if (ticks > 0xFFFFULL) {
        return 0xFFFFU;
    }
    return (uint16_t)(ticks - 1ULL);
}

uint32_t rtc_lpm_path_a_next_remaining(
    uint32_t remaining,
    uint16_t slice,
    uint32_t wake_flags,
    bool arm_rtc,
    bool *done_rtc
) {
    if (done_rtc != 0) {
        *done_rtc = false;
    }
    if (!arm_rtc || (wake_flags & WAKE_SRC_RTC) == 0UL) {
        return remaining;
    }
    if (remaining > (uint32_t)slice) {
        return remaining - (uint32_t)slice;
    }
    if (done_rtc != 0) {
        *done_rtc = true;
    }
    return 0UL;
}

static bool decode_bcd2(uint32_t tens, uint32_t ones, uint32_t *out) {
    if (tens > 9UL || ones > 9UL) {
        return false;
    }
    *out = (tens * 10UL) + ones;
    return true;
}

static bool decode_rtc_dr_days(uint32_t dr, uint32_t *days_out) {
    static const uint8_t mdays[12] = { 31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U };
    uint32_t y_bcd;
    uint32_t y;
    uint32_t m;
    uint32_t d;
    uint32_t max_d;
    uint32_t y_adj;
    uint32_t m_adj;
    uint32_t doy;

    if (!decode_bcd2((dr >> 20U) & 0xFUL, (dr >> 16U) & 0xFUL, &y_bcd)
     || !decode_bcd2((dr >> 12U) & 0x1UL, (dr >> 8U) & 0xFUL, &m)
     || !decode_bcd2((dr >> 4U) & 0x3UL, dr & 0xFUL, &d)) {
        return false;
    }
    if (m < 1UL || m > 12UL) {
        return false;
    }
    y = 2000UL + y_bcd;
    max_d = (uint32_t)mdays[m - 1UL];
    if (m == 2UL && ((y % 4UL) == 0UL) && (((y % 100UL) != 0UL) || ((y % 400UL) == 0UL))) {
        max_d = 29UL;
    }
    if (d < 1UL || d > max_d) {
        return false;
    }
    y_adj = y - ((m <= 2UL) ? 1UL : 0UL);
    m_adj = (m > 2UL) ? (m - 3UL) : (m + 9UL);
    doy = (((153UL * m_adj) + 2UL) / 5UL) + d - 1UL;
    *days_out = (y_adj * 365UL) + (y_adj / 4UL) - (y_adj / 100UL) + (y_adj / 400UL) + doy;
    return true;
}

static bool decode_rtc_tr_ms(uint32_t tr, uint32_t ssr, uint16_t prediv_s, uint32_t *ms_out) {
    uint32_t hr;
    uint32_t mn;
    uint32_t sc;
    uint32_t denom = (uint32_t)prediv_s + 1UL;
    uint32_t clamped_ssr = (ssr > (uint32_t)prediv_s) ? (uint32_t)prediv_s : ssr;
    uint32_t sub_ms;

    if (!decode_bcd2((tr >> 20U) & 0x3UL, (tr >> 16U) & 0xFUL, &hr)
     || !decode_bcd2((tr >> 12U) & 0x7UL, (tr >> 8U) & 0xFUL, &mn)
     || !decode_bcd2((tr >> 4U) & 0x7UL, tr & 0xFUL, &sc)) {
        return false;
    }
    if (hr >= 24UL || mn >= 60UL || sc >= 60UL) {
        return false;
    }
    sub_ms = (((uint32_t)prediv_s - clamped_ssr) * 1000UL) / denom;
    *ms_out = (((hr * 3600UL) + (mn * 60UL) + sc) * 1000UL) + sub_ms;
    return true;
}

uint32_t rtc_lpm_calc_elapsed_ms(
    uint32_t dr0,
    uint32_t tr0,
    uint32_t ssr0,
    uint32_t dr1,
    uint32_t tr1,
    uint32_t ssr1,
    uint16_t prediv_s
) {
    uint32_t d0 = 0UL;
    uint32_t d1 = 0UL;
    uint32_t t0 = 0UL;
    uint32_t t1 = 0UL;
    uint64_t ms0;
    uint64_t ms1;
    uint64_t diff;

    if (!decode_rtc_dr_days(dr0, &d0) || !decode_rtc_dr_days(dr1, &d1)
     || !decode_rtc_tr_ms(tr0, ssr0, prediv_s, &t0) || !decode_rtc_tr_ms(tr1, ssr1, prediv_s, &t1)) {
        return 0UL;
    }
    ms0 = ((uint64_t)d0 * 86400000ULL) + (uint64_t)t0;
    ms1 = ((uint64_t)d1 * 86400000ULL) + (uint64_t)t1;
    if (ms1 < ms0) {
        return 0UL;
    }
    diff = ms1 - ms0;
    return (diff > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)diff;
}

bool rtc_lpm_stop_masked_needs_rtc(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake) {
    return arm_uart_rx_wake || (arm_rtc_wakeup && (wakeup_sec > 0U));
}

bool rtc_lpm_path_a_route_pa10(bool rtc_armed) {
    return rtc_armed;
}

bool rtc_lpm_can_enter_stop(bool need_rtc, bool rtc_armed, uint8_t row_mask) {
    (void)row_mask;
    return !need_rtc || rtc_armed;
}

uint32_t rtc_lpm_precheck_pins(
    bool vbus_expected_high,
    bool vbus_is_high,
    uint8_t row_mask,
    bool masked_row_high
) {
    if (vbus_expected_high ? !vbus_is_high : vbus_is_high) {
        return WAKE_SRC_USB;
    }
    if (row_mask != 0U && masked_row_high) {
        return WAKE_SRC_KEY;
    }
    return WAKE_SRC_NONE;
}

static bool s_usb_wkup_exti_en = false;

#ifndef HOST_TEST
#include "stm32f4xx.h"
#include "hal/uart_ble.h"

#define ALL_STOP_EXTI_MASK (0x0000003EU | BOARD_IMR_VBUS_UART_ALL | EXTI_IMR_MR18 | EXTI_IMR_MR22)
#define RTC_RETRY_INTERVAL_MS 10000UL

static volatile uint32_t s_wake_flags = WAKE_SRC_NONE;
static volatile uint32_t s_lsi_hz = 32000UL;
static volatile bool s_rtc_ready = false;
static volatile uint32_t s_last_stop_elapsed_ms = 0UL;
static uint32_t s_last_rtc_retry_ms = 0UL;

static void rtc_write_protect(bool unlock) {
    if (unlock) {
        RTC->WPR = 0xCAUL;
        RTC->WPR = 0x53UL;
    } else {
        RTC->WPR = 0xFFUL;
    }
}

static bool rtc_write_prer(uint16_t prediv_s) {
    uint32_t tmout = 200000UL;
    bool ok = false;

    rtc_write_protect(true);
    RTC->ISR |= RTC_ISR_INIT;
    while (((RTC->ISR & RTC_ISR_INITF) == 0UL) && (tmout > 0UL)) {
        tmout--;
    }
    if ((RTC->ISR & RTC_ISR_INITF) != 0UL) {
        RTC->PRER = (uint32_t)prediv_s;
        RTC->PRER = (127UL << 16U) | (uint32_t)prediv_s;
        ok = (RTC->PRER & 0x7FFFUL) == (uint32_t)prediv_s;
    }
    RTC->ISR &= ~RTC_ISR_INIT;
    rtc_write_protect(false);
    return ok;
}

static void rtc_disarm_wakeup(void) {
    uint32_t tmout = 200000UL;

    rtc_write_protect(true);
    RTC->CR &= ~(RTC_CR_WUTE | RTC_CR_WUTIE);
    while (((RTC->ISR & RTC_ISR_WUTWF) == 0UL) && (tmout > 0UL)) {
        tmout--;
    }
    RTC->ISR &= ~RTC_ISR_WUTF;
    EXTI->PR = EXTI_PR_PR22;
    rtc_write_protect(false);
}

static bool rtc_arm_wakeup_raw(uint32_t wucksel, uint16_t reload) {
    uint32_t tmout = 200000UL;

    if (!s_rtc_ready) {
        return false;
    }
    rtc_disarm_wakeup();
    rtc_write_protect(true);
    while (((RTC->ISR & RTC_ISR_WUTWF) == 0UL) && (tmout > 0UL)) {
        tmout--;
    }
    if ((RTC->ISR & RTC_ISR_WUTWF) == 0UL) {
        rtc_write_protect(false);
        return false;
    }
    RTC->CR = (RTC->CR & ~RTC_CR_WUCKSEL_Msk) | (wucksel & RTC_CR_WUCKSEL_Msk);
    RTC->WUTR = (uint32_t)reload;
    RTC->ISR &= ~RTC_ISR_WUTF;
    EXTI->PR = EXTI_PR_PR22;
    RTC->CR |= RTC_CR_WUTIE | RTC_CR_WUTE;
    rtc_write_protect(false);
    return true;
}

static bool rtc_read_time_snapshot(uint32_t *dr_out, uint32_t *tr_out, uint32_t *ssr_out) {
    uint32_t tmout = 200000UL;

    if (!s_rtc_ready) {
        return false;
    }
    rtc_write_protect(true);
    RTC->ISR &= ~RTC_ISR_RSF;
    rtc_write_protect(false);
    while (((RTC->ISR & RTC_ISR_RSF) == 0UL) && (tmout > 0UL)) {
        tmout--;
    }
    if ((RTC->ISR & RTC_ISR_RSF) == 0UL) {
        return false;
    }
    *ssr_out = RTC->SSR;
    *tr_out = RTC->TR;
    *dr_out = RTC->DR;
    return true;
}

#if BOARD_VBUS_EXTI_MUXED
static void exti_vbus_route(bool to_pa10_uart, bool pc10_falling) {
    uint32_t exti_cfg;

    EXTI->IMR &= ~EXTI_IMR_MR10;
    exti_cfg = SYSCFG->EXTICR[2] & ~(0xFUL << 8U);
    if (to_pa10_uart) {
        SYSCFG->EXTICR[2] = exti_cfg;
        EXTI->RTSR &= ~EXTI_RTSR_TR10;
        EXTI->FTSR |= EXTI_FTSR_TR10;
    } else {
        SYSCFG->EXTICR[2] = exti_cfg | (2UL << 8U);
        if (pc10_falling) {
            EXTI->RTSR &= ~EXTI_RTSR_TR10;
            EXTI->FTSR |= EXTI_FTSR_TR10;
        } else {
            EXTI->FTSR &= ~EXTI_FTSR_TR10;
            EXTI->RTSR |= EXTI_RTSR_TR10;
        }
    }
    EXTI->PR = EXTI_PR_PR10;
}
#else
static void exti_vbus_route(bool to_pa10_uart, bool vbus_falling) {
    (void)to_pa10_uart;
    EXTI->IMR &= ~(EXTI_IMR_MR10 | EXTI_IMR_MR14);
    SYSCFG->EXTICR[2] &= ~(0xFUL << 8U);
    SYSCFG->EXTICR[3] = (SYSCFG->EXTICR[3] & ~(0xFUL << 8U)) | (2UL << 8U);
    EXTI->RTSR &= ~EXTI_RTSR_TR10;
    EXTI->FTSR |= EXTI_FTSR_TR10;
    if (vbus_falling) {
        EXTI->RTSR &= ~EXTI_RTSR_TR14;
        EXTI->FTSR |= EXTI_FTSR_TR14;
    } else {
        EXTI->FTSR &= ~EXTI_FTSR_TR14;
        EXTI->RTSR |= EXTI_RTSR_TR14;
    }
    EXTI->PR = EXTI_PR_PR10 | EXTI_PR_PR14;
}
#endif

static bool vbus_changed_from_expected(bool vbus_expected_high) {
    bool high = gpio_read(PIN_VBUS_DET);
    return vbus_expected_high ? !high : high;
}

static void enter_stop_lpds(void) {
    PWR->CR = (PWR->CR & ~(PWR_CR_PDDS | PWR_CR_CWUF))
            | PWR_CR_LPDS
            | PWR_CR_FPDS
            | PWR_CR_LPLVDS
            | PWR_CR_CWUF;
    SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;
    __DSB();
    __WFI();
    __ISB();
    SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;
}

static void record_key_or_uart_exti(uint32_t pr) {
    if ((pr & 0x0000003EU) != 0UL) {
        s_wake_flags |= WAKE_SRC_KEY;
    }
#if BOARD_VBUS_EXTI_MUXED
    if ((pr & EXTI_PR_PR10) != 0UL) {
        if ((SYSCFG->EXTICR[2] & (0xFUL << 8U)) == 0UL) {
            s_wake_flags |= WAKE_SRC_UART;
        } else {
            s_wake_flags |= WAKE_SRC_USB;
        }
    }
    EXTI->PR = pr & (0x0000003EU | EXTI_PR_PR10);
#else
    if ((pr & EXTI_PR_PR10) != 0UL) {
        s_wake_flags |= WAKE_SRC_UART;
    }
    if ((pr & EXTI_PR_PR14) != 0UL) {
        s_wake_flags |= WAKE_SRC_USB;
    }
    EXTI->PR = pr & (0x0000003EU | BOARD_IMR_VBUS_UART_ALL);
#endif
}

void EXTI1_IRQHandler(void) {
    record_key_or_uart_exti(EXTI->PR & EXTI_PR_PR1);
}

void EXTI2_IRQHandler(void) {
    record_key_or_uart_exti(EXTI->PR & EXTI_PR_PR2);
}

void EXTI3_IRQHandler(void) {
    record_key_or_uart_exti(EXTI->PR & EXTI_PR_PR3);
}

void EXTI4_IRQHandler(void) {
    record_key_or_uart_exti(EXTI->PR & EXTI_PR_PR4);
}

void EXTI9_5_IRQHandler(void) {
    record_key_or_uart_exti(EXTI->PR & EXTI_PR_PR5);
}

void EXTI15_10_IRQHandler(void) {
    record_key_or_uart_exti(EXTI->PR & BOARD_PR_VBUS_UART_ALL);
}

void RTC_WKUP_IRQHandler(void) {
    if ((RTC->ISR & RTC_ISR_WUTF) != 0UL) {
        RTC->ISR &= ~RTC_ISR_WUTF;
    }
    EXTI->PR = EXTI_PR_PR22;
    s_wake_flags |= WAKE_SRC_RTC;
}

void OTG_FS_WKUP_IRQHandler(void) {
    EXTI->PR = EXTI_PR_PR18;
    s_wake_flags |= WAKE_SRC_USB;
}

static bool rtc_enable_lsi_clock(bool wait_ready) {
    volatile uint32_t tmp;
    uint32_t tmout = wait_ready ? 200000UL : 0UL;
    uint32_t bdcr_chk;

    PWR->CR |= PWR_CR_DBP;
    tmp = PWR->CR;
    (void)tmp;

    if (rtc_lpm_needs_bdrst(RCC->BDCR)) {
        volatile uint32_t *bkp_regs = &RTC->BKP0R;
        uint32_t saved_bkp[5];
        uint32_t i;

        for (i = 0U; i < 5U; ++i) {
            saved_bkp[i] = bkp_regs[i];
        }
        RCC->BDCR |= RCC_BDCR_BDRST;
        __DSB();
        RCC->BDCR &= ~RCC_BDCR_BDRST;
        __DSB();
        PWR->CR |= PWR_CR_DBP;
        tmp = PWR->CR;
        (void)tmp;
        for (i = 0U; i < 5U; ++i) {
            bkp_regs[i] = saved_bkp[i];
        }
    }

    RCC->BDCR &= ~(RCC_BDCR_LSEON | RCC_BDCR_LSEBYP);
    RCC->CSR |= RCC_CSR_LSION;
    while (((RCC->CSR & RCC_CSR_LSIRDY) == 0UL) && (tmout > 0UL)) {
        tmout--;
    }
    if ((RCC->CSR & RCC_CSR_LSIRDY) == 0UL) {
        return false;
    }

    RCC->BDCR = (RCC->BDCR & ~RCC_BDCR_RTCSEL_Msk) | RCC_BDCR_RTCSEL_1 | RCC_BDCR_RTCEN;
    bdcr_chk = RCC->BDCR;
    return (((bdcr_chk & RCC_BDCR_RTCSEL_Msk) == RCC_BDCR_RTCSEL_1)
         && ((bdcr_chk & RCC_BDCR_RTCEN) != 0UL));
}

void rtc_lpm_init(void) {
    volatile uint32_t tmp;
    static const struct {
        IRQn_Type irq;
        uint32_t prio;
    } wake_irqs[] = {
        { EXTI1_IRQn, 1U },
        { EXTI2_IRQn, 1U },
        { EXTI3_IRQn, 1U },
        { EXTI4_IRQn, 1U },
        { EXTI9_5_IRQn, 1U },
        { EXTI15_10_IRQn, 1U },
        { RTC_WKUP_IRQn, 2U },
        { OTG_FS_WKUP_IRQn, 1U }
    };
    uint32_t i;

    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    tmp = RCC->APB1ENR;
    (void)tmp;
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    tmp = RCC->APB2ENR;
    (void)tmp;
    __DSB();

    SYSCFG->EXTICR[0] &= ~(0xFFF0UL);
    SYSCFG->EXTICR[1] &= ~(0x00FFUL);
    EXTI->RTSR |= 0x0000003EU | EXTI_RTSR_TR18 | EXTI_RTSR_TR22;
    EXTI->FTSR &= ~(0x0000003EU | EXTI_FTSR_TR18 | EXTI_FTSR_TR22);
    EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
    EXTI->PR = ALL_STOP_EXTI_MASK;

    for (i = 0U; i < (uint32_t)(sizeof(wake_irqs) / sizeof(wake_irqs[0])); ++i) {
        NVIC_SetPriority(wake_irqs[i].irq, wake_irqs[i].prio);
        NVIC_EnableIRQ(wake_irqs[i].irq);
    }

    s_rtc_ready = rtc_enable_lsi_clock(true);
    s_last_rtc_retry_ms = millis();
    if (s_rtc_ready) {
        (void)rtc_lpm_calibrate_lsi();
    }
}

uint32_t rtc_lpm_calibrate_lsi(void) {
    uint32_t captures[3] = { 0 };
    uint32_t idx = 0U;
    uint32_t tmout = 200000UL;
    uint32_t measured = 0UL;
    uint32_t tim_clk;
    uint32_t ppre1 = (RCC->CFGR & RCC_CFGR_PPRE1_Msk) >> RCC_CFGR_PPRE1_Pos;
    volatile uint32_t tmp;

    tim_clk = rtc_lpm_calc_tim5_clk_hz(clock_sysclk_mhz() * 1000000UL, ppre1);

    RCC->APB1ENR |= RCC_APB1ENR_TIM5EN;
    tmp = RCC->APB1ENR;
    (void)tmp;

    TIM5->CR1 = 0UL;
    TIM5->PSC = 0UL;
    TIM5->ARR = 0xFFFFFFFFUL;
    TIM5->OR = TIM_OR_TI4_RMP_0;
    TIM5->CCMR2 = TIM_CCMR2_CC4S_0 | TIM_CCMR2_IC4PSC_Msk;
    TIM5->CCER = TIM_CCER_CC4E;
    TIM5->SR = 0UL;
    TIM5->EGR = TIM_EGR_UG;
    TIM5->CR1 = TIM_CR1_CEN;

    while (idx < 3U && tmout > 0UL) {
        if ((TIM5->SR & TIM_SR_CC4IF) != 0UL) {
            captures[idx++] = TIM5->CCR4;
            TIM5->SR = ~TIM_SR_CC4IF;
        }
        tmout--;
    }

    TIM5->CR1 = 0UL;
    TIM5->OR = 0UL;
    RCC->APB1ENR &= ~RCC_APB1ENR_TIM5EN;

    if (idx == 3U && rtc_lpm_calc_lsi_from_capture(tim_clk, captures[1], captures[2], &measured)) {
        if (rtc_write_prer(rtc_lpm_calc_prediv_s(measured))) {
            s_lsi_hz = measured;
        }
    }
    return s_lsi_hz;
}

uint32_t rtc_lpm_get_lsi_hz(void) {
    return s_lsi_hz;
}

bool rtc_lpm_is_ready(void) {
    return s_rtc_ready;
}

bool rtc_lpm_poll_recovery(void) {
    if (!s_rtc_ready && ((millis() - s_last_rtc_retry_ms) >= RTC_RETRY_INTERVAL_MS)) {
        s_last_rtc_retry_ms = millis();
        s_rtc_ready = rtc_enable_lsi_clock(false);
        if (s_rtc_ready) {
            (void)rtc_lpm_calibrate_lsi();
        }
    }
    return s_rtc_ready;
}

uint32_t rtc_lpm_get_last_elapsed_ms(void) {
    return s_last_stop_elapsed_ms;
}

static uint32_t prepare_stop_and_precheck(bool vbus_expected_high, uint8_t row_mask, uint16_t col_mask) {
    uint32_t pre_wake;

    s_last_stop_elapsed_ms = 0UL;
    uart_ble_flush_tx();
    matrix_prepare_stop_wake_masked(row_mask, col_mask);
    EXTI->PR = 0x3EU;
    pre_wake = rtc_lpm_precheck_pins(
        vbus_expected_high,
        gpio_read(PIN_VBUS_DET),
        row_mask,
        matrix_masked_row_high(row_mask)
    );
    if (pre_wake != WAKE_SRC_NONE) {
        matrix_restore_after_stop();
    }
    return pre_wake;
}

static void finalize_stop_exit(
    bool have_t0,
    uint32_t dr0,
    uint32_t tr0,
    uint32_t ssr0,
    uint32_t fallback_ms
) {
    uint32_t dr1 = 0UL;
    uint32_t tr1 = 0UL;
    uint32_t ssr1 = 0UL;

    uart_ble_request_wake();
    EXTI->FTSR &= ~EXTI_FTSR_TR10;
    if (have_t0 && rtc_read_time_snapshot(&dr1, &tr1, &ssr1)) {
        uint16_t live_prediv_s = (uint16_t)(RTC->PRER & 0x7FFFUL);
        s_last_stop_elapsed_ms = rtc_lpm_calc_elapsed_ms(dr0, tr0, ssr0, dr1, tr1, ssr1, live_prediv_s);
    } else {
        s_last_stop_elapsed_ms = fallback_ms;
    }
    clock_init_hsi_16mhz();
    matrix_restore_after_stop();
    (void)rtc_lpm_poll_recovery();
}

uint32_t lpm_enter_stop_masked_vbus(
    bool arm_rtc_wakeup,
    uint16_t wakeup_sec,
    bool arm_uart_rx_wake,
    bool vbus_expected_high,
    uint8_t row_mask,
    uint16_t col_mask
) {
    uint32_t row_exti = rtc_lpm_row_mask_to_exti(row_mask);
    uint32_t remaining = wakeup_sec;
    uint32_t result;
    uint32_t dr0 = 0UL;
    uint32_t tr0 = 0UL;
    uint32_t ssr0 = 0UL;
    uint32_t slice_elapsed_ms = 0UL;
    bool have_t0;
    bool entered_stop = false;

    if (__get_PRIMASK() != 0UL) {
        s_last_stop_elapsed_ms = 0UL;
        return WAKE_SRC_NONE;
    }
    result = prepare_stop_and_precheck(vbus_expected_high, row_mask, col_mask);
    if (result != WAKE_SRC_NONE) {
        return result;
    }

    have_t0 = rtc_read_time_snapshot(&dr0, &tr0, &ssr0);
    clock_systick_enable(false);

    if (arm_uart_rx_wake) {
        for (;;) {
            uint16_t slice = LIGHT_STOP_VBUS_POLL_SEC;
            uint32_t wake_mask = row_exti | BOARD_IMR_VBUS_LINE | (vbus_expected_high ? EXTI_IMR_MR18 : 0UL);
            uint32_t pm;
            bool rtc_armed;
            bool use_pa10;
            bool done_rtc = false;

            if (arm_rtc_wakeup && remaining > 0UL && remaining < LIGHT_STOP_VBUS_POLL_SEC) {
                slice = (uint16_t)remaining;
            }
            rtc_armed = rtc_arm_wakeup_raw(4UL, (uint16_t)(slice - 1U));
            if (!rtc_lpm_can_enter_stop(true, rtc_armed, row_mask)) {
                result = WAKE_SRC_NONE;
                break;
            }
            use_pa10 = rtc_lpm_path_a_route_pa10(rtc_armed);
            wake_mask |= BOARD_IMR_UART_LINE(use_pa10);
            exti_vbus_route(use_pa10, vbus_expected_high);
            if (rtc_armed) {
                wake_mask |= EXTI_IMR_MR22;
            }
            s_wake_flags = WAKE_SRC_NONE;
            EXTI->PR = ALL_STOP_EXTI_MASK;
            pm = __get_PRIMASK();
            __disable_irq();
            if (vbus_changed_from_expected(vbus_expected_high)) {
                __set_PRIMASK(pm);
                result = WAKE_SRC_USB;
                break;
            }
            if (row_mask != 0U && matrix_masked_row_high(row_mask)) {
                __set_PRIMASK(pm);
                result = WAKE_SRC_KEY;
                break;
            }
            if (use_pa10 && !gpio_read(PIN_UART_RX)) {
                __set_PRIMASK(pm);
                result = WAKE_SRC_UART;
                break;
            }
            entered_stop = true;
            EXTI->IMR |= wake_mask;
            enter_stop_lpds();
            EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
            __set_PRIMASK(pm);
            __ISB();

            if (vbus_changed_from_expected(vbus_expected_high)) {
                result = WAKE_SRC_USB;
                break;
            }
            if (!rtc_armed || ((s_wake_flags & (WAKE_SRC_KEY | WAKE_SRC_USB | WAKE_SRC_UART)) != 0UL)) {
                result = s_wake_flags;
                break;
            }
            if ((s_wake_flags & WAKE_SRC_RTC) != 0UL) {
                slice_elapsed_ms += (uint32_t)slice * 1000UL;
            }
            remaining = rtc_lpm_path_a_next_remaining(remaining, slice, s_wake_flags, arm_rtc_wakeup, &done_rtc);
            if (done_rtc) {
                result = WAKE_SRC_RTC;
                break;
            }
        }
        rtc_disarm_wakeup();
    } else {
        uint32_t wake_mask = row_exti | BOARD_IMR_VBUS_LINE | (vbus_expected_high ? EXTI_IMR_MR18 : 0UL);
        bool need_rtc = rtc_lpm_stop_masked_needs_rtc(arm_rtc_wakeup, wakeup_sec, false);
        bool rtc_armed = false;
        uint32_t pm;

        exti_vbus_route(false, vbus_expected_high);
        if (need_rtc) {
            rtc_armed = rtc_arm_wakeup_raw(4UL, (uint16_t)(wakeup_sec - 1U));
            if (rtc_armed) {
                wake_mask |= EXTI_IMR_MR22;
            }
        }
        if (!rtc_lpm_can_enter_stop(need_rtc, rtc_armed, row_mask)) {
            rtc_disarm_wakeup();
            EXTI->FTSR &= ~EXTI_FTSR_TR10;
            clock_systick_enable(true);
            matrix_restore_after_stop();
            s_last_stop_elapsed_ms = 0UL;
            return WAKE_SRC_NONE;
        }
        uart_ble_set_clock_gate(false);
        s_wake_flags = WAKE_SRC_NONE;
        EXTI->PR = ALL_STOP_EXTI_MASK;
        pm = __get_PRIMASK();
        __disable_irq();
        if (vbus_changed_from_expected(vbus_expected_high)) {
            __set_PRIMASK(pm);
            result = WAKE_SRC_USB;
        } else if (row_mask != 0U && matrix_masked_row_high(row_mask)) {
            __set_PRIMASK(pm);
            result = WAKE_SRC_KEY;
        } else {
            entered_stop = true;
            EXTI->IMR |= wake_mask;
            enter_stop_lpds();
            EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
            __set_PRIMASK(pm);
            __ISB();
            result = s_wake_flags;
            if ((result & WAKE_SRC_RTC) != 0UL) {
                slice_elapsed_ms = (uint32_t)wakeup_sec * 1000UL;
            }
        }
        rtc_disarm_wakeup();
        uart_ble_set_clock_gate(true);
    }

    if (entered_stop) {
        finalize_stop_exit(have_t0, dr0, tr0, ssr0, slice_elapsed_ms);
    } else {
        EXTI->FTSR &= ~EXTI_FTSR_TR10;
        clock_systick_enable(true);
        matrix_restore_after_stop();
        s_last_stop_elapsed_ms = 0UL;
    }
    if (result == WAKE_SRC_NONE && vbus_changed_from_expected(vbus_expected_high)) {
        result = WAKE_SRC_USB;
    }
    return result;
}

uint32_t lpm_enter_stop_ms_vbus(
    uint16_t wakeup_ms,
    bool vbus_expected_high,
    uint8_t row_mask,
    uint16_t col_mask
) {
    uint32_t row_exti = rtc_lpm_row_mask_to_exti(row_mask);
    uint32_t wake_mask = row_exti | BOARD_IMR_VBUS_LINE | (vbus_expected_high ? EXTI_IMR_MR18 : 0UL);
    uint16_t reload;
    uint32_t result;
    uint32_t dr0 = 0UL;
    uint32_t tr0 = 0UL;
    uint32_t ssr0 = 0UL;
    uint32_t pm;
    bool have_t0;
    bool rtc_armed;
    bool entered_stop = false;

    if (__get_PRIMASK() != 0UL) {
        s_last_stop_elapsed_ms = 0UL;
        return WAKE_SRC_NONE;
    }
    result = prepare_stop_and_precheck(vbus_expected_high, row_mask, col_mask);
    if (result != WAKE_SRC_NONE) {
        return result;
    }

    reload = rtc_lpm_calc_stop_ms_reload(s_lsi_hz, wakeup_ms);
    have_t0 = rtc_read_time_snapshot(&dr0, &tr0, &ssr0);
    clock_systick_enable(false);
    exti_vbus_route(false, vbus_expected_high);
    rtc_armed = rtc_arm_wakeup_raw(0UL, reload);
    if (!rtc_lpm_can_enter_stop(true, rtc_armed, row_mask)) {
        rtc_disarm_wakeup();
        EXTI->FTSR &= ~EXTI_FTSR_TR10;
        clock_systick_enable(true);
        matrix_restore_after_stop();
        s_last_stop_elapsed_ms = 0UL;
        return WAKE_SRC_NONE;
    }
    if (rtc_armed) {
        wake_mask |= EXTI_IMR_MR22;
    }
    s_wake_flags = WAKE_SRC_NONE;
    EXTI->PR = ALL_STOP_EXTI_MASK;
    pm = __get_PRIMASK();
    __disable_irq();
    if (vbus_changed_from_expected(vbus_expected_high)) {
        __set_PRIMASK(pm);
        result = WAKE_SRC_USB;
    } else if (row_mask != 0U && matrix_masked_row_high(row_mask)) {
        __set_PRIMASK(pm);
        result = WAKE_SRC_KEY;
    } else {
        entered_stop = true;
        EXTI->IMR |= wake_mask;
        enter_stop_lpds();
        EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
        __set_PRIMASK(pm);
        __ISB();
        result = s_wake_flags;
    }
    rtc_disarm_wakeup();
    if (entered_stop) {
        finalize_stop_exit(have_t0, dr0, tr0, ssr0, (result == WAKE_SRC_RTC) ? (uint32_t)wakeup_ms : 0UL);
    } else {
        EXTI->FTSR &= ~EXTI_FTSR_TR10;
        clock_systick_enable(true);
        matrix_restore_after_stop();
        s_last_stop_elapsed_ms = 0UL;
    }
    return result;
}

uint32_t lpm_enter_usb_suspend_stop(void) {
    uint32_t wake_mask = rtc_lpm_row_mask_to_exti(0x1FU) | EXTI_IMR_MR18 | BOARD_IMR_VBUS_LINE;
    uint32_t result;
    uint32_t dr0 = 0UL;
    uint32_t tr0 = 0UL;
    uint32_t ssr0 = 0UL;
    uint32_t pm;
    bool have_t0;
    bool entered_stop = false;

    if (__get_PRIMASK() != 0UL) {
        s_last_stop_elapsed_ms = 0UL;
        return WAKE_SRC_NONE;
    }
    s_last_stop_elapsed_ms = 0UL;
    matrix_prepare_stop_wake_masked(0x1FU, 0x7FFFU);
    result = rtc_lpm_precheck_pins(true, gpio_read(PIN_VBUS_DET), 0x1FU, matrix_masked_row_high(0x1FU));
    if (result != WAKE_SRC_NONE) {
        matrix_restore_after_stop();
        return result;
    }

    have_t0 = rtc_read_time_snapshot(&dr0, &tr0, &ssr0);
    clock_systick_enable(false);
    exti_vbus_route(false, true);

    s_wake_flags = WAKE_SRC_NONE;
    EXTI->PR = ALL_STOP_EXTI_MASK;
    pm = __get_PRIMASK();
    __disable_irq();
    if (!gpio_read(PIN_VBUS_DET)) {
        __set_PRIMASK(pm);
        result = WAKE_SRC_USB;
    } else if (matrix_masked_row_high(0x1FU)) {
        __set_PRIMASK(pm);
        result = WAKE_SRC_KEY;
    } else {
        entered_stop = true;
        EXTI->IMR |= wake_mask;
        enter_stop_lpds();
        EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
        if (s_usb_wkup_exti_en) {
            EXTI->RTSR |= EXTI_RTSR_TR18;
            EXTI->IMR |= EXTI_IMR_MR18;
        }
        __set_PRIMASK(pm);
        __ISB();
        result = s_wake_flags;
    }

    if (entered_stop) {
        finalize_stop_exit(have_t0, dr0, tr0, ssr0, 0UL);
    } else {
        EXTI->FTSR &= ~EXTI_FTSR_TR10;
        clock_systick_enable(true);
        matrix_restore_after_stop();
        s_last_stop_elapsed_ms = 0UL;
    }
    return result;
}

void rtc_lpm_set_usb_wkup_exti(bool enable) {
    s_usb_wkup_exti_en = enable;
    if (enable) {
        EXTI->RTSR |= EXTI_RTSR_TR18;
        EXTI->PR = EXTI_PR_PR18;
        EXTI->IMR |= EXTI_IMR_MR18;
    } else {
        EXTI->IMR &= ~EXTI_IMR_MR18;
        EXTI->PR = EXTI_PR_PR18;
    }
}

bool rtc_lpm_take_usb_wkup(void) {
    uint32_t pm = __get_PRIMASK();
    bool hit;

    __disable_irq();
    hit = (s_wake_flags & WAKE_SRC_USB) != 0UL;
    s_wake_flags &= ~WAKE_SRC_USB;
    __set_PRIMASK(pm);
    return hit;
}
#else
static uint32_t s_test_lsi_hz = 32000UL;
static uint32_t s_test_wake_result = WAKE_SRC_KEY;
static bool s_test_rtc_ready = true;
static uint32_t s_test_elapsed_ms = 0UL;
static uint32_t s_test_last_elapsed_ms = 0UL;
static uint32_t s_test_stop_calls = 0UL;
static bool s_test_last_arm_rtc = false;
static uint16_t s_test_last_sec = 0U;
static bool s_test_last_uart_wake = false;
static bool s_test_last_vbus_high = false;
static uint8_t s_test_last_rm = 0U;
static uint16_t s_test_last_cm = 0U;
static uint16_t s_test_last_ms = 0U;
static bool s_test_precheck_vbus = false;
static bool s_test_precheck_row = false;
static bool s_test_clock_restored = false;
static bool s_test_usb_wkup = false;

void rtc_lpm_test_reset(void) {
    s_test_lsi_hz = 32000UL;
    s_test_wake_result = WAKE_SRC_KEY;
    s_test_rtc_ready = true;
    s_test_elapsed_ms = 0UL;
    s_test_last_elapsed_ms = 0UL;
    s_test_stop_calls = 0UL;
    s_test_last_arm_rtc = false;
    s_test_last_sec = 0U;
    s_test_last_uart_wake = false;
    s_test_last_vbus_high = false;
    s_test_last_rm = 0U;
    s_test_last_cm = 0U;
    s_test_last_ms = 0U;
    s_test_precheck_vbus = false;
    s_test_precheck_row = false;
    s_test_clock_restored = false;
    s_usb_wkup_exti_en = false;
    s_test_usb_wkup = false;
}

void rtc_lpm_set_usb_wkup_exti(bool enable) {
    s_usb_wkup_exti_en = enable;
}

bool rtc_lpm_take_usb_wkup(void) {
    bool hit = s_test_usb_wkup;

    s_test_usb_wkup = false;
    return hit;
}

void rtc_lpm_test_set_usb_wkup(bool pending) {
    s_test_usb_wkup = pending;
}

bool rtc_lpm_test_usb_wkup_exti_enabled(void) {
    return s_usb_wkup_exti_en;
}

void rtc_lpm_test_set_wake_result(uint32_t src) {
    s_test_wake_result = src;
}

void rtc_lpm_test_set_ready(bool ready) {
    s_test_rtc_ready = ready;
}

void rtc_lpm_test_set_elapsed_ms(uint32_t ms) {
    s_test_elapsed_ms = ms;
}

void rtc_lpm_test_set_precheck(bool vbus_mismatch, bool row_high) {
    s_test_precheck_vbus = vbus_mismatch;
    s_test_precheck_row = row_high;
}

bool rtc_lpm_test_last_clock_restored(void) {
    return s_test_clock_restored;
}

uint32_t rtc_lpm_test_get_stop_calls(void) {
    return s_test_stop_calls;
}

void rtc_lpm_test_get_last_params(
    bool *arm_rtc,
    uint16_t *sec,
    bool *uart_wake,
    uint8_t *rm,
    uint16_t *cm,
    uint16_t *ms_out
) {
    if (arm_rtc != 0) {
        *arm_rtc = s_test_last_arm_rtc;
    }
    if (sec != 0) {
        *sec = s_test_last_sec;
    }
    if (uart_wake != 0) {
        *uart_wake = s_test_last_uart_wake;
    }
    if (rm != 0) {
        *rm = s_test_last_rm;
    }
    if (cm != 0) {
        *cm = s_test_last_cm;
    }
    if (ms_out != 0) {
        *ms_out = s_test_last_ms;
    }
}

bool rtc_lpm_test_get_last_vbus_high(void) {
    return s_test_last_vbus_high;
}

void rtc_lpm_init(void) {
    s_test_lsi_hz = 32000UL;
    s_test_rtc_ready = true;
}

uint32_t rtc_lpm_calibrate_lsi(void) {
    return s_test_lsi_hz;
}

uint32_t rtc_lpm_get_lsi_hz(void) {
    return s_test_lsi_hz;
}

bool rtc_lpm_is_ready(void) {
    return s_test_rtc_ready;
}

bool rtc_lpm_poll_recovery(void) {
    return s_test_rtc_ready;
}

uint32_t rtc_lpm_get_last_elapsed_ms(void) {
    return s_test_last_elapsed_ms;
}

static uint32_t host_precheck(bool vbus_expected_high, uint8_t row_mask) {
    bool pin_vbus = vbus_expected_high ? !s_test_precheck_vbus : s_test_precheck_vbus;

    s_test_clock_restored = false;
    s_test_last_elapsed_ms = 0UL;
    return rtc_lpm_precheck_pins(vbus_expected_high, pin_vbus, row_mask, s_test_precheck_row);
}

uint32_t lpm_enter_stop_masked_vbus(
    bool arm_rtc_wakeup,
    uint16_t wakeup_sec,
    bool arm_uart_rx_wake,
    bool vbus_expected_high,
    uint8_t row_mask,
    uint16_t col_mask
) {
    uint32_t pre = host_precheck(vbus_expected_high, row_mask);
    bool need_rtc = rtc_lpm_stop_masked_needs_rtc(arm_rtc_wakeup, wakeup_sec, arm_uart_rx_wake);

    if (pre != WAKE_SRC_NONE) {
        return pre;
    }
    if (!rtc_lpm_can_enter_stop(need_rtc, s_test_rtc_ready, row_mask)) {
        return WAKE_SRC_NONE;
    }
    s_test_stop_calls++;
    uart_ble_request_wake();
    s_test_last_arm_rtc = arm_rtc_wakeup;
    s_test_last_sec = wakeup_sec;
    s_test_last_uart_wake = arm_uart_rx_wake;
    s_test_last_vbus_high = vbus_expected_high;
    s_test_last_rm = row_mask;
    s_test_last_cm = col_mask;
    s_test_last_ms = 0U;
    s_test_last_elapsed_ms = s_test_elapsed_ms;
    clock_init_hsi_16mhz();
    s_test_clock_restored = true;
    return s_test_wake_result;
}

uint32_t lpm_enter_stop_ms_vbus(
    uint16_t wakeup_ms,
    bool vbus_expected_high,
    uint8_t row_mask,
    uint16_t col_mask
) {
    uint32_t pre = host_precheck(vbus_expected_high, row_mask);

    if (pre != WAKE_SRC_NONE) {
        return pre;
    }
    if (!rtc_lpm_can_enter_stop(true, s_test_rtc_ready, row_mask)) {
        return WAKE_SRC_NONE;
    }
    s_test_stop_calls++;
    uart_ble_request_wake();
    s_test_last_arm_rtc = true;
    s_test_last_sec = 0U;
    s_test_last_uart_wake = false;
    s_test_last_vbus_high = vbus_expected_high;
    s_test_last_rm = row_mask;
    s_test_last_cm = col_mask;
    s_test_last_ms = wakeup_ms;
    s_test_last_elapsed_ms = s_test_elapsed_ms;
    clock_init_hsi_16mhz();
    s_test_clock_restored = true;
    return s_test_wake_result;
}

uint32_t lpm_enter_usb_suspend_stop(void) {
    uint32_t pre = host_precheck(true, 0x1FU);

    if (pre != WAKE_SRC_NONE) {
        return pre;
    }
    s_test_stop_calls++;
    uart_ble_request_wake();
    s_test_last_arm_rtc = false;
    s_test_last_sec = 0U;
    s_test_last_uart_wake = false;
    s_test_last_vbus_high = true;
    s_test_last_rm = 0x1FU;
    s_test_last_cm = 0x7FFFU;
    s_test_last_ms = 0U;
    s_test_last_elapsed_ms = s_test_elapsed_ms;
    clock_init_hsi_16mhz();
    s_test_clock_restored = true;
    return s_test_wake_result;
}
#endif

uint32_t lpm_enter_stop_masked(
    bool arm_rtc_wakeup,
    uint16_t wakeup_sec,
    bool arm_uart_rx_wake,
    uint8_t row_mask,
    uint16_t col_mask
) {
    return lpm_enter_stop_masked_vbus(arm_rtc_wakeup, wakeup_sec, arm_uart_rx_wake, false, row_mask, col_mask);
}

uint32_t lpm_enter_stop_ms(uint16_t wakeup_ms, uint8_t row_mask, uint16_t col_mask) {
    return lpm_enter_stop_ms_vbus(wakeup_ms, false, row_mask, col_mask);
}

uint32_t lpm_enter_stop(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake) {
    return lpm_enter_stop_masked_vbus(arm_rtc_wakeup, wakeup_sec, arm_uart_rx_wake, false, 0x1FU, 0x7FFFU);
}
