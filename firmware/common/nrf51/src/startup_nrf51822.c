#include <stdint.h>
#include "nrf.h"

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;

extern int main(void);

void Default_Handler(void) {
    NVIC_SystemReset();
    for (;;) {
        __WFI();
    }
}

void HardFault_Handler(void) {
    NVIC_SystemReset();
    for (;;) {
        __WFI();
    }
}

void Reset_Handler(void) {
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;

    __disable_irq();
    NRF_POWER->RAMON |= (POWER_RAMON_ONRAM0_Msk | POWER_RAMON_ONRAM1_Msk);
    NRF_POWER->RAMONB |= (POWER_RAMONB_ONRAM2_Msk | POWER_RAMONB_ONRAM3_Msk);
    while (dst < &_edata) {
        *dst++ = *src++;
    }
    for (dst = &_sbss; dst < &_ebss; ++dst) {
        *dst = 0UL;
    }
    __DSB();
    __ISB();
    __enable_irq();
    (void)main();
    NVIC_SystemReset();
    for (;;) {
        __WFI();
    }
}

#define WEAK_ALIAS __attribute__((weak, alias("Default_Handler")))

void NMI_Handler(void) WEAK_ALIAS;
void SVC_Handler(void) WEAK_ALIAS;
void PendSV_Handler(void) WEAK_ALIAS;
void SysTick_Handler(void) WEAK_ALIAS;
void POWER_CLOCK_IRQHandler(void) WEAK_ALIAS;
void RADIO_IRQHandler(void) WEAK_ALIAS;
void UART0_IRQHandler(void) WEAK_ALIAS;
void SPI0_TWI0_IRQHandler(void) WEAK_ALIAS;
void SPI1_TWI1_IRQHandler(void) WEAK_ALIAS;
void GPIOTE_IRQHandler(void) WEAK_ALIAS;
void ADC_IRQHandler(void) WEAK_ALIAS;
void TIMER0_IRQHandler(void) WEAK_ALIAS;
void TIMER1_IRQHandler(void) WEAK_ALIAS;
void TIMER2_IRQHandler(void) WEAK_ALIAS;
void RTC0_IRQHandler(void) WEAK_ALIAS;
void TEMP_IRQHandler(void) WEAK_ALIAS;
void RNG_IRQHandler(void) WEAK_ALIAS;
void ECB_IRQHandler(void) WEAK_ALIAS;
void CCM_AAR_IRQHandler(void) WEAK_ALIAS;
void WDT_IRQHandler(void) WEAK_ALIAS;
void RTC1_IRQHandler(void) WEAK_ALIAS;
void QDEC_IRQHandler(void) WEAK_ALIAS;
void LPCOMP_IRQHandler(void) WEAK_ALIAS;
void SWI0_IRQHandler(void) WEAK_ALIAS;
void SWI1_IRQHandler(void) WEAK_ALIAS;
void SWI2_IRQHandler(void) WEAK_ALIAS;
void SWI3_IRQHandler(void) WEAK_ALIAS;
void SWI4_IRQHandler(void) WEAK_ALIAS;
void SWI5_IRQHandler(void) WEAK_ALIAS;

typedef void (*isr_fn_t)(void);

__attribute__((section(".isr_vector"), used))
const isr_fn_t g_pfnVectors[48] = {
    [0] = (isr_fn_t)(uintptr_t)&_estack,
    [1] = Reset_Handler,
    [2] = NMI_Handler,
    [3] = HardFault_Handler,
    [11] = SVC_Handler,
    [14] = PendSV_Handler,
    [15] = SysTick_Handler,
    [16 + POWER_CLOCK_IRQn] = POWER_CLOCK_IRQHandler,
    [16 + RADIO_IRQn] = RADIO_IRQHandler,
    [16 + UART0_IRQn] = UART0_IRQHandler,
    [16 + SPI0_TWI0_IRQn] = SPI0_TWI0_IRQHandler,
    [16 + SPI1_TWI1_IRQn] = SPI1_TWI1_IRQHandler,
    [16 + GPIOTE_IRQn] = GPIOTE_IRQHandler,
    [16 + ADC_IRQn] = ADC_IRQHandler,
    [16 + TIMER0_IRQn] = TIMER0_IRQHandler,
    [16 + TIMER1_IRQn] = TIMER1_IRQHandler,
    [16 + TIMER2_IRQn] = TIMER2_IRQHandler,
    [16 + RTC0_IRQn] = RTC0_IRQHandler,
    [16 + TEMP_IRQn] = TEMP_IRQHandler,
    [16 + RNG_IRQn] = RNG_IRQHandler,
    [16 + ECB_IRQn] = ECB_IRQHandler,
    [16 + CCM_AAR_IRQn] = CCM_AAR_IRQHandler,
    [16 + WDT_IRQn] = WDT_IRQHandler,
    [16 + RTC1_IRQn] = RTC1_IRQHandler,
    [16 + QDEC_IRQn] = QDEC_IRQHandler,
    [16 + LPCOMP_IRQn] = LPCOMP_IRQHandler,
    [16 + SWI0_IRQn] = SWI0_IRQHandler,
    [16 + SWI1_IRQn] = SWI1_IRQHandler,
    [16 + SWI2_IRQn] = SWI2_IRQHandler,
    [16 + SWI3_IRQn] = SWI3_IRQHandler,
    [16 + SWI4_IRQn] = SWI4_IRQHandler,
    [16 + SWI5_IRQn] = SWI5_IRQHandler
};
