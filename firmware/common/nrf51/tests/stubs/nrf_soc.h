#ifndef TEST_STUB_NRF_SOC_H
#define TEST_STUB_NRF_SOC_H

#include <stdint.h>

#define NRF_POWER_DCDC_DISABLE 0UL
#define NRF_POWER_MODE_LOWPWR 1UL

uint32_t sd_power_dcdc_mode_set(uint32_t dcdc_mode);
uint32_t sd_power_mode_set(uint32_t power_mode);
uint32_t sd_power_system_off(void);
uint32_t sd_evt_get(uint32_t *p_evt_id);
uint32_t sd_app_evt_wait(void);
uint32_t sd_power_gpregret_set(uint32_t gpregret_msk);
uint32_t sd_power_gpregret_clr(uint32_t gpregret_msk);

#endif
