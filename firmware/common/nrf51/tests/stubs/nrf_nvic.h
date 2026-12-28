#ifndef TEST_STUB_NRF_NVIC_H
#define TEST_STUB_NRF_NVIC_H

#include <stdint.h>
#include "nrf.h"

typedef struct {
    uint32_t __irq_enabled;
} nrf_nvic_state_t;

extern nrf_nvic_state_t nrf_nvic_state;

uint32_t sd_nvic_SetPriority(IRQn_Type irq, uint32_t priority);
uint32_t sd_nvic_ClearPendingIRQ(IRQn_Type irq);
uint32_t sd_nvic_EnableIRQ(IRQn_Type irq);
uint32_t sd_nvic_DisableIRQ(IRQn_Type irq);
uint32_t sd_nvic_SystemReset(void);
uint32_t sd_nvic_critical_region_enter(uint8_t *p_is_nested_critical_region);
uint32_t sd_nvic_critical_region_exit(uint8_t is_nested_critical_region);

#endif
