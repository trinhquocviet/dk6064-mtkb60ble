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
    uint32_t col_a;
    uint32_t col_b;
    uint32_t a_moder;
    uint32_t a_pupdr;
    uint32_t b_moder;
    uint32_t b_pupdr;

    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN;
    __DSB();

    a_moder = GPIOA->MODER;
    a_pupdr = GPIOA->PUPDR;
    b_moder = GPIOB->MODER;
    b_pupdr = GPIOB->PUPDR;

    GPIOA->BSRR = GPIO_BSRR_BR1;
    GPIOA->MODER = (a_moder & ~(3UL << (1U * 2U))) | (1UL << (1U * 2U));
    GPIOA->PUPDR = a_pupdr & ~(3UL << (1U * 2U));

    GPIOB->MODER = (b_moder & ~((3UL << (4U * 2U)) | (3UL << (10U * 2U))));
    GPIOB->PUPDR = (b_pupdr & ~((3UL << (4U * 2U)) | (3UL << (10U * 2U))))
                 | (1UL << (4U * 2U)) | (1UL << (10U * 2U));

    boot_delay_30us();

    col_a = (GPIOB->IDR & GPIO_IDR_ID4) ? 1UL : 0UL;
    col_b = (GPIOB->IDR & GPIO_IDR_ID10) ? 1UL : 0UL;

    GPIOA->MODER = a_moder;
    GPIOA->PUPDR = a_pupdr;
    GPIOB->MODER = b_moder;
    GPIOB->PUPDR = b_pupdr;

    if (col_a == 0UL || col_b == 0UL) {
        bootloader_jump_uf2();
    }
#endif
}
