#include "hal/clock.h"
#include "board_mtkb60ble.h"
#include "hal/uart_ble.h"
#include "stm32f4xx.h"

static volatile uint32_t s_ms_ticks = 0U;
static bool s_usb_pll_active = false;

void SysTick_Handler(void) {
    s_ms_ticks++;
}

static void systick_reconfigure(uint32_t hclk_hz) {
    SysTick->CTRL = 0U;
    SysTick->LOAD = (hclk_hz / 1000U) - 1U;
    SysTick->VAL = 0U;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
}

void clock_systick_enable(bool enable) {
    if (enable) {
        SysTick->CTRL |= SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
    } else {
        SysTick->CTRL &= ~(SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk);
    }
}

void clock_init_hsi_16mhz(void) {
    /* Ensure HSI is ON and ready */
    RCC->CR |= RCC_CR_HSION;
    while ((RCC->CR & RCC_CR_HSIRDY) == 0U) {}

    /* Switch SYSCLK to HSI */
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW_Msk) | RCC_CFGR_SW_HSI;
    while ((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_HSI) {}

    /* Reset prescalers: AHB=/1, APB1=/1, APB2=/1 */
    RCC->CFGR &= ~(RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk);

    /* 0 wait states at 16 MHz + instruction/data caches */
    FLASH->ACR = FLASH_ACR_ICEN | FLASH_ACR_DCEN | FLASH_ACR_PRFTEN | FLASH_ACR_LATENCY_0WS;

    /* Power down PLL and HSE */
    RCC->CR &= ~(RCC_CR_PLLON | RCC_CR_HSEON | RCC_CR_CSSON);

    /* Switch to VOS Scale 3 (lower active current at 16 MHz on battery, PLL must be OFF) */
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    PWR->CR = (PWR->CR & ~PWR_CR_VOS_Msk) | (1UL << PWR_CR_VOS_Pos);

    SystemCoreClock = MTKB60BLE_BLE_SYSCLK_HZ;
    s_usb_pll_active = false;
    systick_reconfigure(SystemCoreClock);
    uart_ble_set_pclk(MTKB60BLE_BLE_APB2_HZ);
}

bool clock_enter_usb_48mhz(void) {
    if (s_usb_pll_active && (RCC->CFGR & RCC_CFGR_SWS_Msk) == RCC_CFGR_SWS_PLL) {
        return true;
    }

    /* Make sure PLL is off before changing VOS or PLLCFGR */
    if (RCC->CR & RCC_CR_PLLON) {
        RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW_Msk) | RCC_CFGR_SW_HSI;
        while ((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_HSI) {}
        RCC->CR &= ~RCC_CR_PLLON;
        while (RCC->CR & RCC_CR_PLLRDY) {}
    }

    /* Enable PWR clock & VOS Scale 2 (allows up to 84 MHz; written while PLL is OFF) */
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    PWR->CR = (PWR->CR & ~PWR_CR_VOS_Msk) | (2UL << PWR_CR_VOS_Pos);

    /* Start 16 MHz HSE crystal with timeout */
    RCC->CR |= RCC_CR_HSEON;
    uint32_t timeout = 200000U;
    while ((RCC->CR & RCC_CR_HSERDY) == 0U) {
        if (--timeout == 0U) {
            clock_init_hsi_16mhz();
            return false;
        }
    }

    /* 16 MHz HSE -> /16 = 1 MHz VCO in -> *192 = 192 MHz VCO -> /4 = 48 MHz SYSCLK & USB */
    RCC->PLLCFGR = (16UL << RCC_PLLCFGR_PLLM_Pos) |
                   (192UL << RCC_PLLCFGR_PLLN_Pos) |
                   (1UL << RCC_PLLCFGR_PLLP_Pos) | /* 01 = div 4 */
                   RCC_PLLCFGR_PLLSRC_HSE |
                   (4UL << RCC_PLLCFGR_PLLQ_Pos);

    RCC->CR |= RCC_CR_PLLON;
    timeout = 200000U;
    while ((RCC->CR & RCC_CR_PLLRDY) == 0U) {
        if (--timeout == 0U) {
            clock_init_hsi_16mhz();
            return false;
        }
    }

    /* 1 wait state for 48 MHz @ 2.7..3.6V */
    FLASH->ACR = FLASH_ACR_ICEN | FLASH_ACR_DCEN | FLASH_ACR_PRFTEN | FLASH_ACR_LATENCY_1WS;

    /* AHB=/1 (48 MHz), APB1=/2 (24 MHz), APB2=/1 (48 MHz) */
    RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk)) |
                RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV2 | RCC_CFGR_PPRE2_DIV1;

    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW_Msk) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL) {}

    SystemCoreClock = MTKB60BLE_USB_SYSCLK_HZ;
    s_usb_pll_active = true;
    systick_reconfigure(SystemCoreClock);
    uart_ble_set_pclk(MTKB60BLE_USB_APB2_HZ);
    return true;
}

void clock_enter_ble_16mhz(void) {
    /* Power down USB OTG_FS PHY and gate its AHB2 clock first */
    if (RCC->AHB2ENR & RCC_AHB2ENR_OTGFSEN) {
        USB_OTG_FS->GCCFG = 0U;
        RCC->AHB2ENR &= ~RCC_AHB2ENR_OTGFSEN;
    }
    clock_init_hsi_16mhz();
}

uint32_t clock_get_sysclk_hz(void) {
    return SystemCoreClock;
}

uint32_t clock_get_apb2_hz(void) {
    return s_usb_pll_active ? MTKB60BLE_USB_APB2_HZ : MTKB60BLE_BLE_APB2_HZ;
}

bool clock_is_usb_pll_active(void) {
    return s_usb_pll_active;
}

uint32_t millis(void) {
    return s_ms_ticks;
}

void delay_ms(uint32_t ms) {
    uint32_t start = s_ms_ticks;
    while ((uint32_t)(s_ms_ticks - start) < ms) {
        __WFI();
    }
}

void delay_us(uint32_t us) {
    /* Approximate calibrated loop (~4 cycles/iter at Cortex-M4) */
    uint32_t cycles = (SystemCoreClock / 1000000UL) * us;
    uint32_t iters = cycles / 4UL;
    while (iters--) {
        __NOP();
    }
}
