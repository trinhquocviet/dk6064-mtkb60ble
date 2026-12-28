#ifndef TEST_STUB_NRF_NVIC_H
#define TEST_STUB_NRF_NVIC_H

#include <stdint.h>

uint32_t sd_nvic_SetPriority(int irq, uint32_t priority);
uint32_t sd_nvic_ClearPendingIRQ(int irq);
uint32_t sd_nvic_EnableIRQ(int irq);
uint32_t sd_nvic_SystemReset(void);

#endif
