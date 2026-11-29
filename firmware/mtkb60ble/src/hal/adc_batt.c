#include "hal/adc_batt.h"
#include "board_mtkb60ble.h"
#include <stdbool.h>
#include <string.h>

void adc_batt_init(adc_batt_state_t *st) {
    memset(st, 0, sizeof(*st));
    st->pct = BATT_LEVEL_OK;
    st->vdda_mv = (uint16_t)STM32F401_VREFINT_CAL_MV;
    st->vbat_mv = 0U;
}

uint16_t adc_batt_calc_vdda_mv(uint16_t vref_raw, uint16_t vrefint_cal) {
    if (vref_raw == 0U) {
        return (uint16_t)STM32F401_VREFINT_CAL_MV;
    }
    uint16_t cal = (vrefint_cal == 0U || vrefint_cal == 0xFFFFU)
                       ? (uint16_t)STM32F401_VREFINT_CAL_FALLBACK
                       : vrefint_cal;
    uint32_t vdda = (STM32F401_VREFINT_CAL_MV * (uint32_t)cal + ((uint32_t)vref_raw / 2U)) / (uint32_t)vref_raw;
    if (vdda < 1800UL) vdda = 1800UL;
    if (vdda > 3600UL) vdda = 3600UL;
    return (uint16_t)vdda;
}

uint8_t adc_batt_vdda_to_level(uint16_t vdda_mv, uint8_t prev_level) {
    uint16_t low = BATT_LOW_MV;
    uint16_t crit = BATT_CRIT_MV;
    /* Hysteresis: leaving a lower level needs +BATT_HYST_MV */
    if (prev_level <= BATT_LEVEL_LOW) low = (uint16_t)(low + BATT_HYST_MV);
    if (prev_level <= BATT_LEVEL_CRIT) crit = (uint16_t)(crit + BATT_HYST_MV);
    if (vdda_mv < crit) return BATT_LEVEL_CRIT;
    if (vdda_mv < low) return BATT_LEVEL_LOW;
    return BATT_LEVEL_OK;
}

void adc_batt_apply_sample(adc_batt_state_t *st, uint16_t vref_raw, uint16_t vrefint_cal) {
    uint16_t vdda_mv = adc_batt_calc_vdda_mv(vref_raw, vrefint_cal);
    uint8_t raw_pct = adc_batt_vdda_to_level(vdda_mv, st->pct);
    st->raw_adc = 0U;     /* PB0 not usable on this PCB */
    st->vbat_mv = 0U;     /* battery voltage unknown (no divider) */
    st->vref_raw = vref_raw;
    st->vdda_mv = vdda_mv;
    if (st->sample_count == 0U) {
        st->pct = raw_pct;
        st->low_streak = (raw_pct <= 10U) ? 1U : 0U;
    } else {
        /* Glitch filter: a drop to LOW (> 30 %) or CRIT (<= 10 %) needs 3 consecutive samples;
         * recovery is immediate (hysteresis already applied in adc_batt_vdda_to_level). */
        if (raw_pct <= 10U) {
            if (st->low_streak < 255U) {
                st->low_streak++;
            }
        } else {
            st->low_streak = 0U;
        }
        bool big_drop = (st->pct > raw_pct) && ((uint8_t)(st->pct - raw_pct) > 30U);
        if (big_drop) {
            if (st->drop_streak < 255U) {
                st->drop_streak++;
            }
        } else {
            st->drop_streak = 0U;
        }
        bool drop_unconfirmed = big_drop && (st->drop_streak < 3U);
        bool low_unconfirmed = (raw_pct <= 10U) && (st->low_streak < 3U);
        if (!drop_unconfirmed && !low_unconfirmed) {
            st->pct = raw_pct;
            st->drop_streak = 0U;
        }
    }
    st->sample_count++;
}

void adc_batt_note_ble_tx(adc_batt_state_t *st, uint8_t pct) {
    st->last_ble_tx_pct = pct;
}

#ifndef HOST_TEST
#include "hal/clock.h"
#include "stm32f4xx.h"

static uint16_t read_channel_avg4(uint8_t ch) {
    uint32_t sum = 0U;
    for (uint8_t i = 0; i < 4U; i++) {
        ADC1->SR = 0U;
        ADC1->SQR3 = (uint32_t)ch;
        ADC1->CR2 |= ADC_CR2_SWSTART;
        uint32_t guard = 200000U;
        while ((ADC1->SR & ADC_SR_EOC) == 0U && --guard > 0U) {}
        sum += (uint32_t)(ADC1->DR & 0x0FFFU);
    }
    return (uint16_t)((sum + 2U) / 4U);
}

void adc_batt_sample_hw(adc_batt_state_t *st) {
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
    (void)RCC->APB2ENR;

    /* PCLK2/4 (12 MHz) on 48 MHz USB, PCLK2/2 (8 MHz) on 16 MHz BLE; TSVREFE for VREFINT */
    uint32_t pre = clock_is_usb_pll_active() ? ADC_CCR_ADCPRE_0 : 0U;
    ADC->CCR = (ADC->CCR & ~ADC_CCR_ADCPRE_Msk) | pre | ADC_CCR_TSVREFE;

    ADC1->CR1 = 0U;
    ADC1->CR2 = ADC_CR2_ADON;
    ADC1->SQR1 = 0U; /* 1 regular conversion */
    ADC1->SMPR1 = (ADC1->SMPR1 & ~ADC_SMPR1_SMP17_Msk) | (7UL << ADC_SMPR1_SMP17_Pos); /* 480 cycles CH17 */

    /* Wait >= 10 us t_START for internal VREFINT buffer startup */
    delay_us(15U);

    uint16_t vref_raw = read_channel_avg4(BATT_VREF_CHANNEL);

    /* Power down ADC1, internal VREFINT buffer, and APB2 clock immediately to avoid STOP leakage */
    ADC1->CR2 &= ~ADC_CR2_ADON;
    ADC->CCR &= ~ADC_CCR_TSVREFE;
    RCC->APB2ENR &= ~RCC_APB2ENR_ADC1EN;

    uint16_t vrefint_cal = *(const volatile uint16_t *)STM32F401_VREFINT_CAL_ADDR;
    adc_batt_apply_sample(st, vref_raw, vrefint_cal);
}
void adc_batt_probe_hw(uint8_t smp, uint16_t *min, uint16_t *max, uint16_t *avg) {
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
    (void)RCC->APB2ENR;
    uint32_t pre = clock_is_usb_pll_active() ? ADC_CCR_ADCPRE_0 : 0U;
    ADC->CCR = (ADC->CCR & ~(ADC_CCR_ADCPRE_Msk | ADC_CCR_TSVREFE)) | pre;
    ADC1->CR1 = 0U;
    ADC1->CR2 = ADC_CR2_ADON;
    ADC1->SQR1 = 0U;
    ADC1->SMPR2 = (ADC1->SMPR2 & ~ADC_SMPR2_SMP8_Msk) | ((uint32_t)(smp & 7U) << ADC_SMPR2_SMP8_Pos);
    delay_us(15U);
    uint16_t lo = 0xFFFFU, hi = 0U;
    uint32_t sum = 0U;
    for (uint8_t i = 0; i < 16U; i++) {
        ADC1->SR = 0U;
        ADC1->SQR3 = BATT_ADC_CHANNEL;
        ADC1->CR2 |= ADC_CR2_SWSTART;
        uint32_t guard = 200000U;
        while ((ADC1->SR & ADC_SR_EOC) == 0U && --guard > 0U) {}
        uint16_t v = (uint16_t)(ADC1->DR & 0x0FFFU);
        if (v < lo) lo = v;
        if (v > hi) hi = v;
        sum += v;
    }
    ADC1->CR2 &= ~ADC_CR2_ADON;
    RCC->APB2ENR &= ~RCC_APB2ENR_ADC1EN;
    *min = lo; *max = hi; *avg = (uint16_t)(sum / 16U);
}
#endif /* !HOST_TEST */
