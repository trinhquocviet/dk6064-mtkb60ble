#ifndef HAL_ADC_BATT_H
#define HAL_ADC_BATT_H

#include <stdint.h>

typedef struct {
    uint8_t  pct;
    uint16_t raw_adc;
    uint16_t vbat_mv;
    uint16_t vdda_mv;
    uint16_t vref_raw;
    uint32_t sample_count;
    uint8_t  last_ble_tx_pct;
    uint8_t  low_streak;
    uint8_t  drop_streak; /* consecutive samples > 30% below pct (confirmed after 3) */
} adc_batt_state_t;

void adc_batt_init(adc_batt_state_t *st);
uint16_t adc_batt_calc_vdda_mv(uint16_t vref_raw, uint16_t vrefint_cal);
/* Coarse battery level from VDDA (see board_mtkb60ble.h): BATT_LEVEL_OK / LOW / CRIT with hysteresis */
uint8_t adc_batt_vdda_to_level(uint16_t vdda_mv, uint8_t prev_level);
void adc_batt_apply_sample(adc_batt_state_t *st, uint16_t vref_raw, uint16_t vrefint_cal);
void adc_batt_note_ble_tx(adc_batt_state_t *st, uint8_t pct);

#ifndef HOST_TEST
void adc_batt_sample_hw(adc_batt_state_t *st);
/* Diagnostic: 16 conversions of PB0 only (no VREFINT first) at sample-time code smp (0..7) */
void adc_batt_probe_hw(uint8_t smp, uint16_t *min, uint16_t *max, uint16_t *avg);
#endif

#endif /* HAL_ADC_BATT_H */
