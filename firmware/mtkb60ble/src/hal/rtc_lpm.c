#include "hal/rtc_lpm.h"
#include "board_mtkb60ble.h"

uint32_t rtc_lpm_row_mask_to_exti(uint8_t row_mask) {
    /* MTKB60BLE rows: r0=PA1(EXTI1), r1=PA2(EXTI2), r2=PA3(EXTI3), r3=PA4(EXTI4), r4=PA5(EXTI5) */
    uint32_t m = 0U;
    if (row_mask & (1U << 0)) m |= (1UL << 1);
    if (row_mask & (1U << 1)) m |= (1UL << 2);
    if (row_mask & (1U << 2)) m |= (1UL << 3);
    if (row_mask & (1U << 3)) m |= (1UL << 4);
    if (row_mask & (1U << 4)) m |= (1UL << 5);
    return m;
}

#ifndef HOST_TEST
#include "hal/clock.h"
#include "hal/gpio.h"
#include "hal/uart_ble.h"
#include "keyboard/matrix.h"
#include "stm32f4xx.h"

#define LIGHT_STOP_VBUS_POLL_SEC 2U
#define ALL_STOP_EXTI_MASK       (0x3EUL | EXTI_IMR_MR10 | EXTI_IMR_MR22)

static volatile uint32_t s_wake_flags = WAKE_SRC_NONE;
static volatile bool s_exti10_is_uart = false;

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
    if (EXTI->PR & EXTI_PR_PR10) {
        EXTI->PR = EXTI_PR_PR10;
        s_wake_flags |= s_exti10_is_uart ? WAKE_SRC_UART : WAKE_SRC_USB;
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

static void exti10_route(bool to_pa10_uart) {
    EXTI->IMR &= ~EXTI_IMR_MR10;
    /* SYSCFG->EXTICR[2] bits [11:8]: 0 = PA10 (USART1_RX), 2 = PC10 (USB_VBUS_DET) */
    SYSCFG->EXTICR[2] = (SYSCFG->EXTICR[2] & ~0x0F00UL) | (to_pa10_uart ? 0UL : (2UL << 8));
    s_exti10_is_uart = to_pa10_uart;
    EXTI->PR = EXTI_PR_PR10;
    if (to_pa10_uart) {
        EXTI->RTSR &= ~EXTI_RTSR_TR10;
        EXTI->FTSR |= EXTI_FTSR_TR10;
    } else {
        EXTI->FTSR &= ~EXTI_FTSR_TR10;
        EXTI->RTSR |= EXTI_RTSR_TR10;
    }
}

void rtc_lpm_init(void) {
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    (void)RCC->APB2ENR;

    /* Enable backup domain write access */
    PWR->CR |= PWR_CR_DBP;

    /* CRITICAL: NEVER enable LSE because PC14 is OSC32_IN and wired to matrix c1 */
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

    /* EXTI1..3 -> PA1..PA3 (0), EXTI4..5 -> PA4..PA5 (0), default EXTI10 -> PC10 (2) */
    SYSCFG->EXTICR[0] &= ~(0xFFF0UL);
    SYSCFG->EXTICR[1] &= ~(0x00FFUL);
    exti10_route(false);

    EXTI->IMR &= ~ALL_STOP_EXTI_MASK;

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

static void rtc_clear_wutf(void) {
    rtc_unlock();
    RTC->ISR &= ~RTC_ISR_WUTF;
    rtc_lock();
}

static void rtc_disarm_wakeup(void) {
    rtc_unlock();
    RTC->CR &= ~(RTC_CR_WUTE | RTC_CR_WUTIE);
    RTC->ISR &= ~RTC_ISR_WUTF;
    rtc_lock();
    EXTI->RTSR &= ~EXTI_RTSR_TR22;
}

uint32_t lpm_enter_stop_masked(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake,
                               uint8_t row_mask, uint16_t col_mask) {
    s_wake_flags = WAKE_SRC_NONE;

    /* 1. Flush pending UART TX cleanly before STOP */
    uart_ble_flush_tx();

    /* 2. Arm masked matrix rows/cols for EXTI wake (or all Analog when row_mask == 0) */
    matrix_prepare_stop_wake_masked(row_mask, col_mask);

    if (gpio_read(PIN_USB_VBUS_DET)) {
        matrix_restore_after_stop();
        return WAKE_SRC_USB;
    }
    if (row_mask != 0U && matrix_masked_row_high(row_mask)) {
        matrix_restore_after_stop();
        return WAKE_SRC_KEY;
    }

    uint32_t row_exti = rtc_lpm_row_mask_to_exti(row_mask);
    EXTI->RTSR = (EXTI->RTSR & ~(0x3EUL | EXTI_RTSR_TR22)) | row_exti;
    EXTI->FTSR &= ~(0x3EUL | EXTI_FTSR_TR22);

    if (arm_uart_rx_wake) {
        /* Light STOP: multiplex EXTI10 -> PA10 (USART1_RX falling) and poll PC10 every 2 s inside STOP */
        exti10_route(true);
        uint32_t exti_mask = row_exti | EXTI_IMR_MR10 | EXTI_IMR_MR22;
        EXTI->RTSR |= EXTI_RTSR_TR22;

        clock_systick_enable(false);

        uint32_t remaining_sec = arm_rtc_wakeup ? (uint32_t)wakeup_sec : 0U;
        uint16_t armed_slice = 0U;
        uint32_t result = WAKE_SRC_NONE;

        while (1) {
            uint16_t slice_sec = (arm_rtc_wakeup && remaining_sec == 1U) ? 1U : LIGHT_STOP_VBUS_POLL_SEC;
            if (slice_sec != armed_slice) {
                rtc_arm_wakeup(slice_sec);
                armed_slice = slice_sec;
            } else {
                rtc_clear_wutf();
            }

            s_wake_flags = WAKE_SRC_NONE;
            EXTI->PR = 0x0040FFFFUL;
            PWR->CR |= PWR_CR_CWUF;
            __disable_irq();
            EXTI->IMR |= exti_mask;

            if (gpio_read(PIN_USB_VBUS_DET)) {
                EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
                __enable_irq();
                result = WAKE_SRC_USB;
                break;
            }
            if (row_mask != 0U && matrix_masked_row_high(row_mask)) {
                EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
                __enable_irq();
                result = WAKE_SRC_KEY;
                break;
            }
            if (!gpio_read(PIN_UART_RX)) {
                EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
                __enable_irq();
                result = WAKE_SRC_UART;
                break;
            }

            PWR->CR = (PWR->CR & ~PWR_CR_PDDS) | PWR_CR_LPDS | PWR_CR_FPDS | PWR_CR_LPLVDS;
            SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;
            __DSB();
            __WFI();
            __ISB();

            SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;
            __enable_irq();
            __ISB();
            EXTI->IMR &= ~ALL_STOP_EXTI_MASK;

            uint32_t wake = s_wake_flags;
            if (gpio_read(PIN_USB_VBUS_DET)) {
                result = (wake & ~WAKE_SRC_RTC) | WAKE_SRC_USB;
                break;
            }
            if ((wake & (WAKE_SRC_KEY | WAKE_SRC_UART)) != 0U) {
                result = wake & ~WAKE_SRC_RTC;
                break;
            }
            if ((wake & WAKE_SRC_RTC) != 0U) {
                if (arm_rtc_wakeup) {
                    remaining_sec = (remaining_sec > slice_sec) ? (remaining_sec - slice_sec) : 0U;
                    if (remaining_sec == 0U) {
                        result = WAKE_SRC_RTC;
                        break;
                    }
                }
                continue;
            }
            result = wake;
            break;
        }

        rtc_disarm_wakeup();
        clock_systick_enable(true);
        matrix_restore_after_stop();
        return result;
    }

    /* Deep Sleep / Soft-Lock (nRF asleep): gate USART1 OFF and switch EXTI10 -> PC10 (VBUS rising) */
    exti10_route(false);
    uint32_t exti_mask = row_exti | EXTI_IMR_MR10;
    if (arm_rtc_wakeup) {
        rtc_arm_wakeup(wakeup_sec);
        exti_mask |= EXTI_IMR_MR22;
        EXTI->RTSR |= EXTI_RTSR_TR22;
    }

    EXTI->PR = 0x0040FFFFUL;
    PWR->CR |= PWR_CR_CWUF;
    __disable_irq();
    EXTI->IMR |= exti_mask;

    if (gpio_read(PIN_USB_VBUS_DET) || (row_mask != 0U && matrix_masked_row_high(row_mask))) {
        uint32_t early = gpio_read(PIN_USB_VBUS_DET) ? WAKE_SRC_USB : WAKE_SRC_KEY;
        EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
        __enable_irq();
        if (arm_rtc_wakeup) rtc_disarm_wakeup();
        matrix_restore_after_stop();
        return early;
    }

    clock_systick_enable(false);
    uart_ble_set_clock_gate(false);

    PWR->CR = (PWR->CR & ~PWR_CR_PDDS) | PWR_CR_LPDS | PWR_CR_FPDS | PWR_CR_LPLVDS;
    SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;
    __DSB();
    __WFI();
    __ISB();

    SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;
    __enable_irq();
    __ISB();
    EXTI->IMR &= ~ALL_STOP_EXTI_MASK;
    if (arm_rtc_wakeup) {
        rtc_disarm_wakeup();
    }

    uart_ble_set_clock_gate(true);
    clock_systick_enable(true);
    matrix_restore_after_stop();

    return s_wake_flags;
}

uint32_t lpm_enter_stop(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake) {
    return lpm_enter_stop_masked(arm_rtc_wakeup, wakeup_sec, arm_uart_rx_wake, 0x1FU, 0x7FFFU);
}
#endif /* !HOST_TEST */
