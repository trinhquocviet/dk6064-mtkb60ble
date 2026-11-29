#include "hal/rtc_lpm.h"
#include "board_dk6064.h"
#include "hal/clock.h"
#include "hal/gpio.h"
#include "hal/uart_ble.h"
#include "keyboard/matrix.h"
#include "stm32f4xx.h"

static volatile uint32_t s_wake_flags = WAKE_SRC_NONE;

void EXTI1_IRQHandler(void) {
    if (EXTI->PR & EXTI_PR_PR1) {
        EXTI->PR = EXTI_PR_PR1;
        s_wake_flags |= WAKE_SRC_KEY;
    }
}

void EXTI2_IRQHandler(void) {
    if (EXTI->PR & EXTI_PR_PR2) {
        EXTI->PR = EXTI_PR_PR2;
        s_wake_flags |= WAKE_SRC_KEY;
    }
}

void EXTI3_IRQHandler(void) {
    if (EXTI->PR & EXTI_PR_PR3) {
        EXTI->PR = EXTI_PR_PR3;
        s_wake_flags |= WAKE_SRC_KEY;
    }
}

void EXTI4_IRQHandler(void) {
    if (EXTI->PR & EXTI_PR_PR4) {
        EXTI->PR = EXTI_PR_PR4;
        s_wake_flags |= WAKE_SRC_KEY;
    }
}

void EXTI9_5_IRQHandler(void) {
    if (EXTI->PR & EXTI_PR_PR5) {
        EXTI->PR = EXTI_PR_PR5;
        s_wake_flags |= WAKE_SRC_KEY;
    }
}

void EXTI15_10_IRQHandler(void) {
    uint32_t pr = EXTI->PR;
    if (pr & EXTI_PR_PR10) {
        EXTI->PR = EXTI_PR_PR10;
        s_wake_flags |= WAKE_SRC_UART;
    }
    if (pr & EXTI_PR_PR14) {
        EXTI->PR = EXTI_PR_PR14;
        s_wake_flags |= WAKE_SRC_USB;
    }
}

void RTC_WKUP_IRQHandler(void) {
    if (RTC->ISR & RTC_ISR_WUTF) {
        RTC->ISR &= ~RTC_ISR_WUTF;
        s_wake_flags |= WAKE_SRC_RTC;
    }
    if (EXTI->PR & EXTI_PR_PR22) {
        EXTI->PR = EXTI_PR_PR22;
    }
}

static void rtc_unlock(void) {
    RTC->WPR = 0xCAU;
    RTC->WPR = 0x53U;
}

static void rtc_lock(void) {
    RTC->WPR = 0xFFU;
}

void rtc_lpm_init(void) {
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    (void)RCC->APB2ENR;

    /* Enable backup domain write access */
    PWR->CR |= PWR_CR_DBP;

    /* CRITICAL: NEVER enable LSE because PC14 is OSC32_IN and wired to USB VBUS detect */
    RCC->BDCR &= ~(RCC_BDCR_LSEON | RCC_BDCR_LSEBYP);

    /* Enable LSI (~32 kHz) */
    RCC->CSR |= RCC_CSR_LSION;
    uint32_t guard = 200000U;
    while ((RCC->CSR & RCC_CSR_LSIRDY) == 0U && --guard > 0U) {}

    /* If BDCR was configured with a clock source other than LSI, reset backup domain */
    uint32_t rtcsel = RCC->BDCR & RCC_BDCR_RTCSEL_Msk;
    if (rtcsel != RCC_BDCR_RTCSEL_1) {
        if (rtcsel != 0U) {
            RCC->BDCR |= RCC_BDCR_BDRST;
            RCC->BDCR &= ~RCC_BDCR_BDRST;
        }
        RCC->BDCR = (RCC->BDCR & ~RCC_BDCR_RTCSEL_Msk) | RCC_BDCR_RTCSEL_1 | RCC_BDCR_RTCEN;
    } else {
        RCC->BDCR |= RCC_BDCR_RTCEN;
    }

    rtc_unlock();
    /* Disable wakeup timer initially */
    RTC->CR &= ~(RTC_CR_WUTE | RTC_CR_WUTIE);
    guard = 100000U;
    while ((RTC->ISR & RTC_ISR_WUTWF) == 0U && --guard > 0U) {}

    /* Set LSI prescaler (128 * 250 = 32000 -> ~1 Hz ck_spre) in two writes per RM0368 22.6.4 */
    if ((RTC->ISR & RTC_ISR_INITS) == 0U) {
        RTC->ISR |= RTC_ISR_INIT;
        guard = 100000U;
        while ((RTC->ISR & RTC_ISR_INITF) == 0U && --guard > 0U) {}
        RTC->PRER = 249UL;
        RTC->PRER = (127UL << 16) | 249UL;
        RTC->ISR &= ~RTC_ISR_INIT;
    }
    rtc_lock();

    /* Configure SYSCFG EXTI routing once:
     * EXTI1..3 -> PA1..PA3 (0), EXTI4..5 -> PA4..PA5 (0),
     * EXTI10 -> PA10 (0), EXTI14 -> PC14 (2)
     */
    SYSCFG->EXTICR[0] &= ~(0xFFF0UL);
    SYSCFG->EXTICR[1] &= ~(0x00FFUL);
    SYSCFG->EXTICR[2] &= ~(0x0F00UL);
    SYSCFG->EXTICR[3] = (SYSCFG->EXTICR[3] & ~(0x0F00UL)) | (2UL << 8);

    /* Keep all EXTI wake lines masked until entering STOP */
    EXTI->IMR &= ~(0x3EUL | EXTI_IMR_MR10 | EXTI_IMR_MR14 | EXTI_IMR_MR22);

    NVIC_SetPriority(EXTI1_IRQn, 1U);
    NVIC_SetPriority(EXTI2_IRQn, 1U);
    NVIC_SetPriority(EXTI3_IRQn, 1U);
    NVIC_SetPriority(EXTI4_IRQn, 1U);
    NVIC_SetPriority(EXTI9_5_IRQn, 1U);
    NVIC_SetPriority(EXTI15_10_IRQn, 1U);
    NVIC_SetPriority(RTC_WKUP_IRQn, 1U);

    NVIC_EnableIRQ(EXTI1_IRQn);
    NVIC_EnableIRQ(EXTI2_IRQn);
    NVIC_EnableIRQ(EXTI3_IRQn);
    NVIC_EnableIRQ(EXTI4_IRQn);
    NVIC_EnableIRQ(EXTI9_5_IRQn);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
    NVIC_EnableIRQ(RTC_WKUP_IRQn);
}

static void rtc_arm_wakeup(uint16_t wakeup_sec) {
    if (wakeup_sec == 0U) wakeup_sec = 1U;
    rtc_unlock();
    RTC->CR &= ~(RTC_CR_WUTE | RTC_CR_WUTIE);
    uint32_t guard = 100000U;
    while ((RTC->ISR & RTC_ISR_WUTWF) == 0U && --guard > 0U) {}
    RTC->ISR &= ~RTC_ISR_WUTF;
    /* WUCKSEL = 100b -> ck_spre (1 Hz) */
    RTC->CR = (RTC->CR & ~RTC_CR_WUCKSEL_Msk) | RTC_CR_WUCKSEL_2;
    RTC->WUTR = (uint32_t)(wakeup_sec - 1U);
    RTC->CR |= RTC_CR_WUTE | RTC_CR_WUTIE;
    rtc_lock();
}

static void rtc_disarm_wakeup(void) {
    rtc_unlock();
    RTC->CR &= ~(RTC_CR_WUTE | RTC_CR_WUTIE);
    RTC->ISR &= ~RTC_ISR_WUTF;
    rtc_lock();
    EXTI->RTSR &= ~EXTI_RTSR_TR22;
}

static uint32_t row_mask_to_exti_mask(uint8_t row_mask) {
    /* DK6064 rows: r0=PA1(EXTI1), r1=PA2(EXTI2), r2=PA3(EXTI3), r3=PA5(EXTI5), r4=PA4(EXTI4) */
    uint32_t m = 0U;
    if (row_mask & (1U << 0)) m |= EXTI_IMR_MR1;
    if (row_mask & (1U << 1)) m |= EXTI_IMR_MR2;
    if (row_mask & (1U << 2)) m |= EXTI_IMR_MR3;
    if (row_mask & (1U << 3)) m |= EXTI_IMR_MR5;
    if (row_mask & (1U << 4)) m |= EXTI_IMR_MR4;
    return m;
}

uint32_t lpm_enter_stop_masked(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake,
                               uint8_t row_mask, uint16_t col_mask) {
    s_wake_flags = WAKE_SRC_NONE;

    /* 1. Flush any pending UART bytes cleanly before sleeping */
    uart_ble_flush_tx();

    /* 2. Arm masked matrix rows/cols for EXTI wake (or all Analog when row_mask == 0) */
    matrix_prepare_stop_wake_masked(row_mask, col_mask);

    /* 3. Bail out immediately if a monitored row is already down or USB is already plugged */
    if (gpio_read(PIN_USB_VBUS_DET)) {
        matrix_restore_after_stop();
        return WAKE_SRC_USB;
    }
    if (row_mask != 0U && matrix_masked_row_high(row_mask)) {
        matrix_restore_after_stop();
        return WAKE_SRC_KEY;
    }

    /* 4. Configure EXTI edge triggers */
    uint32_t row_exti = row_mask_to_exti_mask(row_mask);
    uint32_t exti_mask = row_exti | EXTI_IMR_MR14; /* EXTI rows + EXTI14 (PC14 USB) */
    EXTI->RTSR = (EXTI->RTSR & ~(0x3EUL | EXTI_RTSR_TR10 | EXTI_RTSR_TR22)) | row_exti | EXTI_RTSR_TR14;
    EXTI->FTSR &= ~(0x3EUL | EXTI_FTSR_TR14 | EXTI_FTSR_TR22);

    if (arm_uart_rx_wake) {
        exti_mask |= EXTI_IMR_MR10;
        EXTI->FTSR |= EXTI_FTSR_TR10;
    } else {
        EXTI->FTSR &= ~EXTI_FTSR_TR10;
    }

    if (arm_rtc_wakeup) {
        rtc_arm_wakeup(wakeup_sec);
        exti_mask |= EXTI_IMR_MR22;
        EXTI->RTSR |= EXTI_RTSR_TR22;
    }

    /* 5. Clear pending EXTI & PWR wake flags, disable IRQs across final race check + WFI */
    EXTI->PR = 0x0040FFFFUL;
    PWR->CR |= PWR_CR_CWUF;
    __disable_irq();
    EXTI->IMR |= exti_mask;

    /* Re-check race condition right before WFI */
    if (gpio_read(PIN_USB_VBUS_DET) || (row_mask != 0U && matrix_masked_row_high(row_mask))) {
        uint32_t early = gpio_read(PIN_USB_VBUS_DET) ? WAKE_SRC_USB : WAKE_SRC_KEY;
        EXTI->IMR &= ~(0x3EUL | EXTI_IMR_MR10 | EXTI_IMR_MR14 | EXTI_IMR_MR22);
        __enable_irq();
        if (arm_rtc_wakeup) rtc_disarm_wakeup();
        matrix_restore_after_stop();
        return early;
    }

    /* 6. Gate SysTick & USART1 (if not waking on UART RX), configure Deep STOP */
    clock_systick_enable(false);
    if (!arm_uart_rx_wake) {
        uart_ble_set_clock_gate(false);
    }

    PWR->CR = (PWR->CR & ~PWR_CR_PDDS) | PWR_CR_LPDS | PWR_CR_FPDS | PWR_CR_LPLVDS;
    SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;
    __DSB();
    __WFI();
    __ISB();

    /* 7. Woken up! Clear SLEEPDEEP, re-enable IRQs so wake ISR populates s_wake_flags */
    SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;
    __enable_irq();
    __ISB();
    EXTI->IMR &= ~(0x3EUL | EXTI_IMR_MR10 | EXTI_IMR_MR14 | EXTI_IMR_MR22);
    if (arm_rtc_wakeup) {
        rtc_disarm_wakeup();
    }

    if (!arm_uart_rx_wake) {
        uart_ble_set_clock_gate(true);
    }
    clock_systick_enable(true);
    matrix_restore_after_stop();

    return s_wake_flags;
}

uint32_t lpm_enter_stop(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake) {
    return lpm_enter_stop_masked(arm_rtc_wakeup, wakeup_sec, arm_uart_rx_wake, 0x1FU, 0x7FFFU);
}
