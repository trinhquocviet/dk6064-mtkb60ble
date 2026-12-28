#include "hal/adc_batt.h"
#include "board.h"
#include "hal/clock.h"

static uint8_t compute_coulomb_pct(const adc_batt_state_t *st) {
    uint64_t cap_uams;
    uint64_t used;
    uint64_t rem_pct;

    if (!st->coulomb_calibrated || st->capacity_mah == 0U) {
        return st->anchor_pct;
    }
    cap_uams = (uint64_t)st->capacity_mah * 3600000000ULL;
    used = (st->used_uams > cap_uams) ? cap_uams : st->used_uams;
    rem_pct = ((cap_uams - used) * 100ULL) / cap_uams;
    if (rem_pct > 100ULL) {
        rem_pct = 100ULL;
    }
    if ((uint8_t)rem_pct < 1U && st->anchor_pct > BATT_PCT_CRIT) {
        return BATT_PCT_CRIT;
    }
    return (uint8_t)rem_pct;
}

static void refresh_reported_pct(adc_batt_state_t *st) {
    if (!st->coulomb_calibrated) {
        st->pct = st->anchor_pct;
        return;
    }
    uint8_t c_pct = compute_coulomb_pct(st);
    st->pct = (st->anchor_pct < c_pct) ? st->anchor_pct : c_pct;
}

void adc_batt_init(adc_batt_state_t *st) {
    if (st == 0) {
        return;
    }
    st->vdda_mv = 3300U;
    st->vref_raw = VREFINT_CAL_DEFAULT;
    st->low_mv = BATT_LOW_MV_DEFAULT;
    st->crit_mv = BATT_CRIT_MV_DEFAULT;
    st->capacity_mah = 0U;
    st->cur_active_ua = 0U;
    st->cur_light_stop_ua = 0U;
    st->cur_deep_sleep_ua = 0U;
    st->cur_suspend_ua = 0U;
    st->pct = BATT_PCT_OK;
    st->anchor_pct = BATT_PCT_OK;
    st->low_streak = 0U;
    st->crit_streak = 0U;
    st->coulomb_calibrated = false;
    st->sample_count = 0UL;
    st->usb_charge_ms = 0UL;
    st->used_uams = 0ULL;
}

uint16_t adc_batt_calc_vdda_mv(uint16_t vref_raw, uint16_t cal) {
    uint32_t mv;

    if (vref_raw == 0U || cal == 0U) {
        return 3300U;
    }
    mv = (3300UL * (uint32_t)cal) / (uint32_t)vref_raw;
    if (mv < 1800UL) {
        mv = 1800UL;
    } else if (mv > 3600UL) {
        mv = 3600UL;
    }
    return (uint16_t)mv;
}

uint8_t adc_batt_vdda_to_level_cfg(uint16_t vdda_mv, uint8_t prev, uint16_t low_mv, uint16_t crit_mv) {
    if (vdda_mv <= crit_mv) {
        return BATT_PCT_CRIT;
    }
    if (prev <= BATT_PCT_CRIT) {
        if ((uint32_t)vdda_mv < ((uint32_t)crit_mv + BATT_HYST_MV)) {
            return BATT_PCT_CRIT;
        }
        return ((uint32_t)vdda_mv < ((uint32_t)low_mv + BATT_HYST_MV)) ? BATT_PCT_LOW : BATT_PCT_OK;
    }
    if (vdda_mv <= low_mv) {
        return BATT_PCT_LOW;
    }
    if (prev <= BATT_PCT_LOW) {
        if ((uint32_t)vdda_mv < ((uint32_t)low_mv + BATT_HYST_MV)) {
            return BATT_PCT_LOW;
        }
    }
    return BATT_PCT_OK;
}

uint8_t adc_batt_vdda_to_level(uint16_t vdda_mv, uint8_t prev) {
    return adc_batt_vdda_to_level_cfg(vdda_mv, prev, BATT_LOW_MV_DEFAULT, BATT_CRIT_MV_DEFAULT);
}

void adc_batt_apply_sample(adc_batt_state_t *st, uint16_t raw, uint16_t cal) {
    uint16_t vdda;
    uint8_t inst;

    if (st == 0) {
        return;
    }
    vdda = adc_batt_calc_vdda_mv(raw, cal);
    st->vref_raw = raw;
    st->vdda_mv = vdda;
    st->sample_count++;

    inst = adc_batt_vdda_to_level_cfg(vdda, st->anchor_pct, st->low_mv, st->crit_mv);
    if (inst == BATT_PCT_CRIT) {
        st->crit_streak++;
        st->low_streak++;
        if (st->crit_streak >= 3U) {
            st->anchor_pct = BATT_PCT_CRIT;
        } else if (st->low_streak >= 3U && st->anchor_pct > BATT_PCT_LOW) {
            st->anchor_pct = BATT_PCT_LOW;
        }
    } else if (inst == BATT_PCT_LOW) {
        st->crit_streak = 0U;
        if (st->anchor_pct == BATT_PCT_CRIT) {
            st->anchor_pct = BATT_PCT_LOW;
        } else {
            st->low_streak++;
            if (st->low_streak >= 3U) {
                st->anchor_pct = BATT_PCT_LOW;
            }
        }
    } else {
        st->crit_streak = 0U;
        st->low_streak = 0U;
        st->anchor_pct = BATT_PCT_OK;
    }
    refresh_reported_pct(st);
}

void adc_batt_configure_coulomb(
    adc_batt_state_t *st,
    uint16_t capacity_mah,
    uint16_t active_ua,
    uint16_t light_stop_ua,
    uint16_t deep_sleep_ua,
    uint16_t suspend_ua,
    uint16_t low_mv,
    uint16_t crit_mv
) {
    if (st == 0) {
        return;
    }
    if (low_mv == 0U || crit_mv == 0U || crit_mv >= low_mv) {
        st->low_mv = BATT_LOW_MV_DEFAULT;
        st->crit_mv = BATT_CRIT_MV_DEFAULT;
    } else {
        st->low_mv = low_mv;
        st->crit_mv = crit_mv;
    }
    st->capacity_mah = capacity_mah;
    st->cur_active_ua = active_ua;
    st->cur_light_stop_ua = light_stop_ua;
    st->cur_deep_sleep_ua = deep_sleep_ua;
    st->cur_suspend_ua = suspend_ua;
    st->coulomb_calibrated = (capacity_mah > 0U) && (active_ua > 0U);
    refresh_reported_pct(st);
}

void adc_batt_accumulate_state(adc_batt_state_t *st, uint8_t tier, uint32_t dt_ms) {
    uint16_t ua = 0U;

    if (st == 0 || dt_ms == 0UL) {
        return;
    }
    if (tier != BATT_TIER_USB_SUSPEND) {
        st->usb_charge_ms = 0UL;
    }
    if (!st->coulomb_calibrated) {
        return;
    }
    switch (tier) {
        case BATT_TIER_ACTIVE:
            ua = st->cur_active_ua;
            break;
        case BATT_TIER_LIGHT_STOP:
            ua = st->cur_light_stop_ua;
            break;
        case BATT_TIER_DEEP_SLEEP:
            ua = st->cur_deep_sleep_ua;
            break;
        case BATT_TIER_USB_SUSPEND:
            ua = 0U;
            break;
        default:
            ua = 0U;
            break;
    }
    uint64_t cap_uams = (uint64_t)st->capacity_mah * 3600000000ULL;
    uint64_t add_uams = (uint64_t)ua * (uint64_t)dt_ms;

    if (cap_uams > 0ULL && add_uams >= (cap_uams - st->used_uams)) {
        st->used_uams = cap_uams;
    } else {
        st->used_uams += add_uams;
    }
    refresh_reported_pct(st);
}

void adc_batt_record_usb_charge(adc_batt_state_t *st, uint32_t dt_ms) {
    if (st == 0) {
        return;
    }
    if (dt_ms == 0UL) {
        st->usb_charge_ms = 0UL;
        return;
    }
    if (dt_ms >= (BATT_FULL_CHARGE_MS - st->usb_charge_ms)) {
        st->usb_charge_ms = BATT_FULL_CHARGE_MS;
        st->used_uams = 0ULL;
        if ((uint32_t)st->vdda_mv >= ((uint32_t)st->low_mv + BATT_HYST_MV)) {
            st->anchor_pct = BATT_PCT_OK;
            st->low_streak = 0U;
            st->crit_streak = 0U;
        }
        refresh_reported_pct(st);
    } else {
        st->usb_charge_ms += dt_ms;
    }
}

#ifndef HOST_TEST
#include "stm32f4xx.h"

void adc_batt_sample_hw(adc_batt_state_t *st) {
    volatile uint32_t tmp;
    uint32_t sum = 0UL;
    uint8_t valid = 0U;
    uint8_t i;
    uint16_t cal = *((const uint16_t *)VREFINT_CAL_ADDR);

    if (st == 0) {
        return;
    }
    if (cal < 1000U || cal > 2200U) {
        cal = VREFINT_CAL_DEFAULT;
    }
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
    tmp = RCC->APB2ENR;
    (void)tmp;

    ADC->CCR = (ADC->CCR & ~ADC_CCR_ADCPRE_Msk) | ADC_CCR_ADCPRE_0 | ADC_CCR_TSVREFE;
    ADC1->SMPR1 |= ADC_SMPR1_SMP17;
    ADC1->SQR1 = 0UL;
    ADC1->SQR3 = 17UL;
    ADC1->CR1 = 0UL;
    ADC1->CR2 = ADC_CR2_ADON;

    delay_us(15U);

    for (i = 0U; i < 4U; ++i) {
        uint32_t tmout = 100000UL;
        ADC1->SR = 0UL;
        ADC1->CR2 |= ADC_CR2_SWSTART;
        while (((ADC1->SR & ADC_SR_EOC) == 0UL) && (tmout > 0UL)) {
            tmout--;
        }
        if ((ADC1->SR & ADC_SR_EOC) != 0UL) {
            sum += (uint32_t)(ADC1->DR & 0x0FFFUL);
            valid++;
        }
    }

    ADC1->CR2 &= ~ADC_CR2_ADON;
    ADC->CCR &= ~ADC_CCR_TSVREFE;
    RCC->APB2ENR &= ~RCC_APB2ENR_ADC1EN;
    if (valid == 4U) {
        adc_batt_apply_sample(st, (uint16_t)(sum >> 2U), cal);
    }
}
#else
static uint16_t s_test_hw_raw = VREFINT_CAL_DEFAULT;
static uint16_t s_test_hw_cal = VREFINT_CAL_DEFAULT;

void adc_batt_test_set_hw_raw(uint16_t raw, uint16_t cal) {
    s_test_hw_raw = raw;
    s_test_hw_cal = cal;
}

void adc_batt_sample_hw(adc_batt_state_t *st) {
    adc_batt_apply_sample(st, s_test_hw_raw, s_test_hw_cal);
}
#endif
