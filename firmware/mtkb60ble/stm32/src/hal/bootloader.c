#include "hal/bootloader.h"
#include "board.h"

#ifndef HOST_TEST
#include "stm32f4xx.h"

static void boot_delay_30us(void) {
    volatile uint32_t count = 160UL;
    while (count > 0UL) {
        count--;
        __NOP();
    }
}
#endif

void bootloader_jump_uf2(void) {
#ifndef HOST_TEST
    __disable_irq();
    *(volatile uint32_t *)(uintptr_t)BOOT_RAM_MAGIC_ADDR = BOOT_RAM_MAGIC_UF2;
    __DSB();
    NVIC_SystemReset();
    for (;;) {
        __NOP();
    }
#endif
}

void bootloader_reset_app(void) {
#ifndef HOST_TEST
    __disable_irq();
    __DSB();
    NVIC_SystemReset();
    for (;;) {
        __NOP();
    }
#endif
}

void bootmagic_check(void) {
#ifndef HOST_TEST
    uint32_t c0;
    uint32_t c9;
    uint32_t r0_moder;
    uint32_t r0_pupdr;
    uint32_t c_moder;
    uint32_t c_pupdr;

    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOCEN;
    __DSB();

    r0_moder = GPIOA->MODER;
    r0_pupdr = GPIOA->PUPDR;
    c_moder = GPIOC->MODER;
    c_pupdr = GPIOC->PUPDR;

    GPIOA->BSRR = GPIO_BSRR_BR1;
    GPIOA->MODER = (r0_moder & ~(3UL << (1U * 2U))) | (1UL << (1U * 2U));
    GPIOA->PUPDR = r0_pupdr & ~(3UL << (1U * 2U));

    GPIOC->MODER = (c_moder & ~((3UL << (13U * 2U)) | (3UL << (4U * 2U))));
    GPIOC->PUPDR = (c_pupdr & ~((3UL << (13U * 2U)) | (3UL << (4U * 2U))))
                 | (1UL << (13U * 2U)) | (1UL << (4U * 2U));

    boot_delay_30us();

    c0 = (GPIOC->IDR & GPIO_IDR_ID13) ? 1UL : 0UL;
    c9 = (GPIOC->IDR & GPIO_IDR_ID4) ? 1UL : 0UL;

    GPIOA->MODER = r0_moder;
    GPIOA->PUPDR = r0_pupdr;
    GPIOC->MODER = c_moder;
    GPIOC->PUPDR = c_pupdr;

    if (c0 == 0UL || c9 == 0UL) {
        bootloader_jump_uf2();
    }
#endif
}
