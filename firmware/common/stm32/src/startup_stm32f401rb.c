#include <stdint.h>
#include "stm32f4xx.h"
#include "board.h"
#include "hal/fault_guard.h"

uint32_t SystemCoreClock = 16000000UL;
const uint8_t AHBPrescTable[16] = {[8]=1, [9]=2, [10]=3, [11]=4, [12]=6, [13]=7, [14]=8, [15]=9};
const uint8_t APBPrescTable[8] = {[4]=1, [5]=2, [6]=3, [7]=4};

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;

extern int main(void);

void SystemInit(void) {
    uint32_t irq_word;

    __disable_irq();
    SysTick->CTRL = 0UL;
    SysTick->LOAD = 0UL;
    SysTick->VAL = 0UL;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
    for (irq_word = 0U; irq_word < 3U; ++irq_word) {
        NVIC->ICPR[irq_word] = 0xFFFFFFFFUL;
        NVIC->ICER[irq_word] = 0xFFFFFFFFUL;
    }
    RCC->AHB2RSTR |= RCC_AHB2RSTR_OTGFSRST;
    RCC->AHB2RSTR &= ~RCC_AHB2RSTR_OTGFSRST;
    RCC->AHB2ENR &= ~RCC_AHB2ENR_OTGFSEN;
    SCB->VTOR = APP_FLASH_BASE;
    SCB->CPACR |= (0xFUL << 20U);
    SystemCoreClock = 16000000UL;
    __DSB();
    __ISB();
}

void SystemCoreClockUpdate(void) {
}

void Reset_Handler(void) {
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;

    SystemInit();
    while (dst < &_edata) {
        *dst++ = *src++;
    }
    for (dst = &_sbss; dst < &_ebss; ++dst) {
        *dst = 0UL;
    }
    (void)main();
    for (;;) {
        __WFI();
    }
}

__attribute__((naked)) void Default_Handler(void) {
    __asm volatile(
        "tst lr, #4\n"
        "ite eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "b fault_guard_handler_c\n"
    );
}

#define WEAK_ALIAS __attribute__((weak, alias("Default_Handler")))

void NMI_Handler(void) WEAK_ALIAS;
void HardFault_Handler(void) WEAK_ALIAS;
void MemManage_Handler(void) WEAK_ALIAS;
void BusFault_Handler(void) WEAK_ALIAS;
void UsageFault_Handler(void) WEAK_ALIAS;
void SVC_Handler(void) WEAK_ALIAS;
void DebugMon_Handler(void) WEAK_ALIAS;
void PendSV_Handler(void) WEAK_ALIAS;
void SysTick_Handler(void) WEAK_ALIAS;

void WWDG_IRQHandler(void) WEAK_ALIAS;
void PVD_IRQHandler(void) WEAK_ALIAS;
void TAMP_STAMP_IRQHandler(void) WEAK_ALIAS;
void RTC_WKUP_IRQHandler(void) WEAK_ALIAS;
void FLASH_IRQHandler(void) WEAK_ALIAS;
void RCC_IRQHandler(void) WEAK_ALIAS;
void EXTI0_IRQHandler(void) WEAK_ALIAS;
void EXTI1_IRQHandler(void) WEAK_ALIAS;
void EXTI2_IRQHandler(void) WEAK_ALIAS;
void EXTI3_IRQHandler(void) WEAK_ALIAS;
void EXTI4_IRQHandler(void) WEAK_ALIAS;
void DMA1_Stream0_IRQHandler(void) WEAK_ALIAS;
void DMA1_Stream1_IRQHandler(void) WEAK_ALIAS;
void DMA1_Stream2_IRQHandler(void) WEAK_ALIAS;
void DMA1_Stream3_IRQHandler(void) WEAK_ALIAS;
void DMA1_Stream4_IRQHandler(void) WEAK_ALIAS;
void DMA1_Stream5_IRQHandler(void) WEAK_ALIAS;
void DMA1_Stream6_IRQHandler(void) WEAK_ALIAS;
void ADC_IRQHandler(void) WEAK_ALIAS;
void EXTI9_5_IRQHandler(void) WEAK_ALIAS;
void TIM1_BRK_TIM9_IRQHandler(void) WEAK_ALIAS;
void TIM1_UP_TIM10_IRQHandler(void) WEAK_ALIAS;
void TIM1_TRG_COM_TIM11_IRQHandler(void) WEAK_ALIAS;
void TIM1_CC_IRQHandler(void) WEAK_ALIAS;
void TIM2_IRQHandler(void) WEAK_ALIAS;
void TIM3_IRQHandler(void) WEAK_ALIAS;
void TIM4_IRQHandler(void) WEAK_ALIAS;
void I2C1_EV_IRQHandler(void) WEAK_ALIAS;
void I2C1_ER_IRQHandler(void) WEAK_ALIAS;
void I2C2_EV_IRQHandler(void) WEAK_ALIAS;
void I2C2_ER_IRQHandler(void) WEAK_ALIAS;
void SPI1_IRQHandler(void) WEAK_ALIAS;
void SPI2_IRQHandler(void) WEAK_ALIAS;
void USART1_IRQHandler(void) WEAK_ALIAS;
void USART2_IRQHandler(void) WEAK_ALIAS;
void EXTI15_10_IRQHandler(void) WEAK_ALIAS;
void RTC_Alarm_IRQHandler(void) WEAK_ALIAS;
void OTG_FS_WKUP_IRQHandler(void) WEAK_ALIAS;
void DMA1_Stream7_IRQHandler(void) WEAK_ALIAS;
void SDIO_IRQHandler(void) WEAK_ALIAS;
void TIM5_IRQHandler(void) WEAK_ALIAS;
void SPI3_IRQHandler(void) WEAK_ALIAS;
void DMA2_Stream0_IRQHandler(void) WEAK_ALIAS;
void DMA2_Stream1_IRQHandler(void) WEAK_ALIAS;
void DMA2_Stream2_IRQHandler(void) WEAK_ALIAS;
void DMA2_Stream3_IRQHandler(void) WEAK_ALIAS;
void DMA2_Stream4_IRQHandler(void) WEAK_ALIAS;
void OTG_FS_IRQHandler(void) WEAK_ALIAS;
void DMA2_Stream5_IRQHandler(void) WEAK_ALIAS;
void DMA2_Stream6_IRQHandler(void) WEAK_ALIAS;
void DMA2_Stream7_IRQHandler(void) WEAK_ALIAS;
void USART6_IRQHandler(void) WEAK_ALIAS;
void I2C3_EV_IRQHandler(void) WEAK_ALIAS;
void I2C3_ER_IRQHandler(void) WEAK_ALIAS;
void FPU_IRQHandler(void) WEAK_ALIAS;
void SPI4_IRQHandler(void) WEAK_ALIAS;

typedef void (*isr_fn_t)(void);

__attribute__((section(".isr_vector"), used))
const isr_fn_t g_pfnVectors[101] = {
    [0] = (isr_fn_t)(uintptr_t)&_estack,
    [1] = Reset_Handler,
    [2] = NMI_Handler,
    [3] = HardFault_Handler,
    [4] = MemManage_Handler,
    [5] = BusFault_Handler,
    [6] = UsageFault_Handler,
    [11] = SVC_Handler,
    [12] = DebugMon_Handler,
    [14] = PendSV_Handler,
    [15] = SysTick_Handler,
    [16 + WWDG_IRQn] = WWDG_IRQHandler,
    [16 + PVD_IRQn] = PVD_IRQHandler,
    [16 + TAMP_STAMP_IRQn] = TAMP_STAMP_IRQHandler,
    [16 + RTC_WKUP_IRQn] = RTC_WKUP_IRQHandler,
    [16 + FLASH_IRQn] = FLASH_IRQHandler,
    [16 + RCC_IRQn] = RCC_IRQHandler,
    [16 + EXTI0_IRQn] = EXTI0_IRQHandler,
    [16 + EXTI1_IRQn] = EXTI1_IRQHandler,
    [16 + EXTI2_IRQn] = EXTI2_IRQHandler,
    [16 + EXTI3_IRQn] = EXTI3_IRQHandler,
    [16 + EXTI4_IRQn] = EXTI4_IRQHandler,
    [16 + DMA1_Stream0_IRQn] = DMA1_Stream0_IRQHandler,
    [16 + DMA1_Stream1_IRQn] = DMA1_Stream1_IRQHandler,
    [16 + DMA1_Stream2_IRQn] = DMA1_Stream2_IRQHandler,
    [16 + DMA1_Stream3_IRQn] = DMA1_Stream3_IRQHandler,
    [16 + DMA1_Stream4_IRQn] = DMA1_Stream4_IRQHandler,
    [16 + DMA1_Stream5_IRQn] = DMA1_Stream5_IRQHandler,
    [16 + DMA1_Stream6_IRQn] = DMA1_Stream6_IRQHandler,
    [16 + ADC_IRQn] = ADC_IRQHandler,
    [16 + EXTI9_5_IRQn] = EXTI9_5_IRQHandler,
    [16 + TIM1_BRK_TIM9_IRQn] = TIM1_BRK_TIM9_IRQHandler,
    [16 + TIM1_UP_TIM10_IRQn] = TIM1_UP_TIM10_IRQHandler,
    [16 + TIM1_TRG_COM_TIM11_IRQn] = TIM1_TRG_COM_TIM11_IRQHandler,
    [16 + TIM1_CC_IRQn] = TIM1_CC_IRQHandler,
    [16 + TIM2_IRQn] = TIM2_IRQHandler,
    [16 + TIM3_IRQn] = TIM3_IRQHandler,
    [16 + TIM4_IRQn] = TIM4_IRQHandler,
    [16 + I2C1_EV_IRQn] = I2C1_EV_IRQHandler,
    [16 + I2C1_ER_IRQn] = I2C1_ER_IRQHandler,
    [16 + I2C2_EV_IRQn] = I2C2_EV_IRQHandler,
    [16 + I2C2_ER_IRQn] = I2C2_ER_IRQHandler,
    [16 + SPI1_IRQn] = SPI1_IRQHandler,
    [16 + SPI2_IRQn] = SPI2_IRQHandler,
    [16 + USART1_IRQn] = USART1_IRQHandler,
    [16 + USART2_IRQn] = USART2_IRQHandler,
    [16 + EXTI15_10_IRQn] = EXTI15_10_IRQHandler,
    [16 + RTC_Alarm_IRQn] = RTC_Alarm_IRQHandler,
    [16 + OTG_FS_WKUP_IRQn] = OTG_FS_WKUP_IRQHandler,
    [16 + DMA1_Stream7_IRQn] = DMA1_Stream7_IRQHandler,
    [16 + SDIO_IRQn] = SDIO_IRQHandler,
    [16 + TIM5_IRQn] = TIM5_IRQHandler,
    [16 + SPI3_IRQn] = SPI3_IRQHandler,
    [16 + DMA2_Stream0_IRQn] = DMA2_Stream0_IRQHandler,
    [16 + DMA2_Stream1_IRQn] = DMA2_Stream1_IRQHandler,
    [16 + DMA2_Stream2_IRQn] = DMA2_Stream2_IRQHandler,
    [16 + DMA2_Stream3_IRQn] = DMA2_Stream3_IRQHandler,
    [16 + DMA2_Stream4_IRQn] = DMA2_Stream4_IRQHandler,
    [16 + OTG_FS_IRQn] = OTG_FS_IRQHandler,
    [16 + DMA2_Stream5_IRQn] = DMA2_Stream5_IRQHandler,
    [16 + DMA2_Stream6_IRQn] = DMA2_Stream6_IRQHandler,
    [16 + DMA2_Stream7_IRQn] = DMA2_Stream7_IRQHandler,
    [16 + USART6_IRQn] = USART6_IRQHandler,
    [16 + I2C3_EV_IRQn] = I2C3_EV_IRQHandler,
    [16 + I2C3_ER_IRQn] = I2C3_ER_IRQHandler,
    [16 + FPU_IRQn] = FPU_IRQHandler,
    [16 + SPI4_IRQn] = SPI4_IRQHandler
};
