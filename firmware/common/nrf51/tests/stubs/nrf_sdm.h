#ifndef TEST_STUB_NRF_SDM_H
#define TEST_STUB_NRF_SDM_H

#include <stdint.h>

#define NRF_CLOCK_LF_SRC_RC 0U
#define NRF_CLOCK_LF_XTAL_ACCURACY_250_PPM 0U

typedef struct {
    uint8_t source;
    uint8_t rc_ctiv;
    uint8_t rc_temp_ctiv;
    uint8_t xtal_accuracy;
} nrf_clock_lf_cfg_t;

typedef void (*nrf_fault_handler_t)(uint32_t id, uint32_t pc, uint32_t info);

uint32_t sd_softdevice_enable(const nrf_clock_lf_cfg_t *p_clock_lf_cfg, nrf_fault_handler_t fault_handler);
uint32_t sd_softdevice_disable(void);

#endif
