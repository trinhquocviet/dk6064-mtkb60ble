#ifndef HAL_ADC_BATT_H
#define HAL_ADC_BATT_H

#include <stdbool.h>
#include <stdint.h>

#define BATT_PCT_OK   100U
#define BATT_PCT_LOW  15U
#define BATT_PCT_CRIT 5U

#define BATT_TIER_ACTIVE       0U
#define BATT_TIER_LIGHT_STOP   1U
#define BATT_TIER_DEEP_SLEEP   2U
#define BATT_TIER_USB_SUSPEND  3U

#define BATT_FULL_CHARGE_MS    14400000UL

typedef struct {
    uint16_t vdda_mv;
    uint16_t vref_raw;
    uint16_t low_mv;
    uint16_t crit_mv;
    uint16_t capacity_mah;
    uint16_t cur_active_ua;
    uint16_t cur_light_stop_ua;
    uint16_t cur_deep_sleep_ua;
    uint16_t cur_suspend_ua;
    uint8_t pct;
    uint8_t anchor_pct;
    uint8_t low_streak;
    uint8_t crit_streak;
    bool coulomb_calibrated;
    uint32_t sample_count;
    uint32_t usb_charge_ms;
    uint64_t used_uams;
} adc_batt_state_t;

void adc_batt_init(adc_batt_state_t *st);
uint16_t adc_batt_calc_vdda_mv(uint16_t vref_raw, uint16_t cal);
uint8_t adc_batt_vdda_to_level(uint16_t vdda_mv, uint8_t prev);
uint8_t adc_batt_vdda_to_level_cfg(uint16_t vdda_mv, uint8_t prev, uint16_t low_mv, uint16_t crit_mv);
void adc_batt_apply_sample(adc_batt_state_t *st, uint16_t raw, uint16_t cal);
void adc_batt_configure_coulomb(
    adc_batt_state_t *st,
    uint16_t capacity_mah,
    uint16_t active_ua,
    uint16_t light_stop_ua,
    uint16_t deep_sleep_ua,
    uint16_t suspend_ua,
    uint16_t low_mv,
    uint16_t crit_mv
);
void adc_batt_accumulate_state(adc_batt_state_t *st, uint8_t tier, uint32_t dt_ms);
void adc_batt_record_usb_charge(adc_batt_state_t *st, uint32_t dt_ms);
void adc_batt_sample_hw(adc_batt_state_t *st);

#ifdef HOST_TEST
void adc_batt_test_set_hw_raw(uint16_t raw, uint16_t cal);
#endif

#endif
