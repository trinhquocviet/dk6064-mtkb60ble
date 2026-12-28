#include <stdint.h>
#include "nrf.h"

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;

extern int main(void);

static void fault_reset(void) {
    NVIC_SystemReset();
}

void Reset_Handler(void) {
    uint32_t *src = &_sidata;
    uint32_t *dst;

    NRF_POWER->RAMON |= (POWER_RAMON_ONRAM0_Msk | POWER_RAMON_ONRAM1_Msk);
    NRF_POWER->RAMONB |= (POWER_RAMONB_ONRAM2_Msk | POWER_RAMONB_ONRAM3_Msk);
    for (dst = &_sdata; dst < &_edata; ++dst) {
        *dst = *src++;
    }
    for (dst = &_sbss; dst < &_ebss; ++dst) {
        *dst = 0UL;
    }
    (void)main();
    fault_reset();
}

typedef void (*isr_fn_t)(void);

__attribute__((section(".isr_vector"), used))
const isr_fn_t g_pfnVectors[48] = {
    [0] = (isr_fn_t)(uintptr_t)&_estack,
    [1] = Reset_Handler,
    [2 ... 47] = fault_reset
};
