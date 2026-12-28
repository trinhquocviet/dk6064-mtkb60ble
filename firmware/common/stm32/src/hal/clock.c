#include "hal/clock.h"
#include "board.h"
#include "hal/gpio.h"
#include "hal/uart_ble.h"

#ifndef HOST_TEST
#include "stm32f4xx.h"

extern uint32_t SystemCoreClock;

static volatile uint32_t s_millis = 0UL;
static volatile uint32_t s_sysclk_mhz = 16UL;

void SysTick_Handler(void) {
    s_millis++;
}

void clock_systick_enable(bool enable) {
    if (enable) {
        uint32_t ticks = (s_sysclk_mhz * 1000UL) - 1UL;
        SysTick->LOAD = ticks;
        SysTick->VAL = 0UL;
        SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk
                      | SysTick_CTRL_TICKINT_Msk
                      | SysTick_CTRL_ENABLE_Msk;
    } else {
        SysTick->CTRL = 0UL;
    }
}

static void clock_apply_vos_scale3(void) {
    volatile uint32_t tmp;

    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    tmp = RCC->APB1ENR;
    (void)tmp;
    __DSB();
    PWR->CR = (PWR->CR & ~PWR_CR_VOS_Msk) | PWR_CR_VOS_0;
    tmp = PWR->CR;
    (void)tmp;
    __DSB();
}

void clock_init_hsi_16mhz(void) {
    uint32_t tmout = 200000UL;

    uart_ble_flush_tx();
    RCC->CR |= RCC_CR_HSION;
    while (((RCC->CR & RCC_CR_HSIRDY) == 0UL) && (tmout > 0UL)) {
        tmout--;
    }
    if ((RCC->CR & RCC_CR_HSIRDY) == 0UL) {
        return;
    }
    RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_SW_Msk | RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk))
              | RCC_CFGR_SW_HSI
              | RCC_CFGR_HPRE_DIV1
              | RCC_CFGR_PPRE1_DIV1
              | RCC_CFGR_PPRE2_DIV1;
    tmout = 200000UL;
    while (((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_HSI) && (tmout > 0UL)) {
        tmout--;
    }
    if ((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_HSI) {
        return;
    }
    RCC->CR &= ~(RCC_CR_PLLON | RCC_CR_HSEON | RCC_CR_CSSON);
    tmout = 200000UL;
    while (((RCC->CR & (RCC_CR_PLLRDY | RCC_CR_HSERDY)) != 0UL) && (tmout > 0UL)) {
        tmout--;
    }
    gpio_cfg(PIN_HSE_IN, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_cfg(PIN_HSE_OUT, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    clock_apply_vos_scale3();
    FLASH->ACR = FLASH_ACR_ICEN | FLASH_ACR_DCEN | FLASH_ACR_PRFTEN | FLASH_ACR_LATENCY_0WS;
    SystemCoreClock = 16000000UL;
    s_sysclk_mhz = 16UL;
    clock_systick_enable(true);
    uart_ble_set_pclk(16000000UL);
}

bool clock_enter_usb_48mhz(void) {
    uint32_t tmout;
    uint32_t pllcfgr;

    if (((RCC->CFGR & RCC_CFGR_SWS_Msk) == RCC_CFGR_SWS_PLL) && (s_sysclk_mhz == 48UL)) {
        return true;
    }
    uart_ble_flush_tx();
    if ((RCC->CR & (RCC_CR_PLLON | RCC_CR_PLLRDY)) != 0UL) {
        clock_init_hsi_16mhz();
        if ((RCC->CR & RCC_CR_PLLRDY) != 0UL) {
            return false;
        }
    }
    clock_apply_vos_scale3();
    gpio_cfg(PIN_HSE_IN, GPIO_MODE_IN, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_cfg(PIN_HSE_OUT, GPIO_MODE_IN, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    RCC->CR |= RCC_CR_HSEON;
    tmout = 200000UL;
    while (((RCC->CR & RCC_CR_HSERDY) == 0UL) && (tmout > 0UL)) {
        tmout--;
    }
    if ((RCC->CR & RCC_CR_HSERDY) == 0UL) {
        clock_init_hsi_16mhz();
        return false;
    }
    pllcfgr = (8UL << RCC_PLLCFGR_PLLM_Pos)
            | (96UL << RCC_PLLCFGR_PLLN_Pos)
            | (1UL << RCC_PLLCFGR_PLLP_Pos)
            | (4UL << RCC_PLLCFGR_PLLQ_Pos)
            | RCC_PLLCFGR_PLLSRC_HSE;
    RCC->PLLCFGR = pllcfgr;
    RCC->CR |= RCC_CR_PLLON;
    tmout = 200000UL;
    while (((RCC->CR & RCC_CR_PLLRDY) == 0UL) && (tmout > 0UL)) {
        tmout--;
    }
    if ((RCC->CR & RCC_CR_PLLRDY) == 0UL) {
        clock_init_hsi_16mhz();
        return false;
    }
    FLASH->ACR = FLASH_ACR_ICEN | FLASH_ACR_DCEN | FLASH_ACR_PRFTEN | FLASH_ACR_LATENCY_1WS;
    RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_SW_Msk | RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk))
              | RCC_CFGR_HPRE_DIV1
              | RCC_CFGR_PPRE1_DIV2
              | RCC_CFGR_PPRE2_DIV1
              | RCC_CFGR_SW_PLL;
    tmout = 200000UL;
    while (((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL) && (tmout > 0UL)) {
        tmout--;
    }
    if ((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL) {
        clock_init_hsi_16mhz();
        return false;
    }
    SystemCoreClock = 48000000UL;
    s_sysclk_mhz = 48UL;
    clock_systick_enable(true);
    uart_ble_set_pclk(48000000UL);
    return true;
}

void clock_enter_ble_16mhz(void) {
    USB_OTG_FS->GCCFG = 0UL;
    RCC->AHB2ENR &= ~RCC_AHB2ENR_OTGFSEN;
    clock_init_hsi_16mhz();
}

uint32_t clock_sysclk_mhz(void) {
    return s_sysclk_mhz;
}

bool clock_is_vos_scale3(void) {
    return (PWR->CR & PWR_CR_VOS_Msk) == PWR_CR_VOS_0;
}

uint32_t millis(void) {
    return s_millis;
}

void clock_advance_millis(uint32_t delta_ms) {
    uint32_t pm = __get_PRIMASK();

    __disable_irq();
    s_millis += delta_ms;
    __set_PRIMASK(pm);
    __ISB();
}

void delay_ms(uint32_t ms) {
    uint32_t start = s_millis;
    while ((s_millis - start) < ms) {
        __WFI();
    }
}

static void delay_loops(uint32_t loops) {
    while (loops > 0UL) {
        loops--;
        __NOP();
    }
}

void delay_us(uint32_t us) {
    uint32_t need = us * s_sysclk_mhz;
    uint32_t span = SysTick->LOAD + 1UL;
    uint32_t last = SysTick->VAL;
    uint32_t elapsed = 0UL;

    if ((SysTick->CTRL & SysTick_CTRL_ENABLE_Msk) == 0UL) {
        delay_loops(need / 4UL);
        return;
    }
    while (elapsed < need) {
        uint32_t val = SysTick->VAL;

        elapsed += (last >= val) ? (last - val) : (last + span - val);
        last = val;
    }
}
#else
static uint32_t s_test_millis = 0UL;
static uint32_t s_test_mhz = 16UL;
static bool s_test_usb_fail = false;
static bool s_test_vos3 = true;

void clock_test_set_millis(uint32_t now_ms) {
    s_test_millis = now_ms;
}

void clock_test_advance_ms(uint32_t delta_ms) {
    s_test_millis += delta_ms;
}

void clock_test_set_usb_fail(bool fail) {
    s_test_usb_fail = fail;
}

void SysTick_Handler(void) {
    s_test_millis++;
}

void clock_init_hsi_16mhz(void) {
    uart_ble_flush_tx();
    s_test_mhz = 16UL;
    s_test_vos3 = true;
    gpio_cfg(PIN_HSE_IN, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_cfg(PIN_HSE_OUT, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    uart_ble_set_pclk(16000000UL);
}

bool clock_enter_usb_48mhz(void) {
    uart_ble_flush_tx();
    gpio_cfg(PIN_HSE_IN, GPIO_MODE_IN, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_cfg(PIN_HSE_OUT, GPIO_MODE_IN, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    if (s_test_usb_fail) {
        clock_init_hsi_16mhz();
        return false;
    }
    s_test_mhz = 48UL;
    s_test_vos3 = true;
    uart_ble_set_pclk(48000000UL);
    return true;
}

void clock_enter_ble_16mhz(void) {
    clock_init_hsi_16mhz();
}

void clock_systick_enable(bool enable) {
    (void)enable;
}

uint32_t clock_sysclk_mhz(void) {
    return s_test_mhz;
}

bool clock_is_vos_scale3(void) {
    return s_test_vos3;
}

uint32_t millis(void) {
    return s_test_millis;
}

void clock_advance_millis(uint32_t delta_ms) {
    s_test_millis += delta_ms;
}

void delay_ms(uint32_t ms) {
    s_test_millis += ms;
}

void delay_us(uint32_t us) {
    (void)us;
}
#endif

bool clock_deadline_due(bool pending, uint32_t at_ms, uint32_t now_ms) {
    return !pending || ((int32_t)(now_ms - at_ms) >= 0);
}
