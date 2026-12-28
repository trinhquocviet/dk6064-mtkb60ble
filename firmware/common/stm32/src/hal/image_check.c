#include "hal/image_check.h"
#include "board.h"

#ifndef HOST_TEST
#include "stm32f4xx.h"
#endif

#ifdef HOST_TEST
static uint32_t crc32_mpeg2_step_byte(uint32_t crc, uint8_t byte) {
    uint32_t i;

    crc ^= (uint32_t)byte << 24U;
    for (i = 0U; i < 8U; ++i) {
        if ((crc & 0x80000000UL) != 0UL) {
            crc = (crc << 1U) ^ 0x04C11DB7UL;
        } else {
            crc <<= 1U;
        }
    }
    return crc;
}
#endif

uint32_t hw_crc32_mpeg2_words(const uint32_t *words, uint32_t word_count, uint32_t skip_idx_a, uint32_t skip_idx_b) {
#ifdef HOST_TEST
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t i;

    if (words == 0) {
        return crc;
    }
    for (i = 0U; i < word_count; ++i) {
        uint32_t w = (i == skip_idx_a || i == skip_idx_b) ? 0UL : words[i];
        crc = crc32_mpeg2_step_byte(crc, (uint8_t)(w & 0xFFU));
        crc = crc32_mpeg2_step_byte(crc, (uint8_t)((w >> 8U) & 0xFFU));
        crc = crc32_mpeg2_step_byte(crc, (uint8_t)((w >> 16U) & 0xFFU));
        crc = crc32_mpeg2_step_byte(crc, (uint8_t)((w >> 24U) & 0xFFU));
    }
    return crc;
#else
    uint32_t i;
    uint32_t res;
    uint32_t prev_en;

    if (words == 0) {
        return 0xFFFFFFFFUL;
    }
    prev_en = RCC->AHB1ENR & RCC_AHB1ENR_CRCEN;
    RCC->AHB1ENR |= RCC_AHB1ENR_CRCEN;
    __DSB();
    CRC->CR = CRC_CR_RESET;
    for (i = 0U; i < word_count; ++i) {
        uint32_t w = (i == skip_idx_a || i == skip_idx_b) ? 0UL : words[i];
        CRC->DR = __REV(w);
    }
    res = CRC->DR;
    if (prev_en == 0UL) {
        RCC->AHB1ENR &= ~RCC_AHB1ENR_CRCEN;
    }
    return res;
#endif
}

static uint32_t read_le32_unaligned(const uint8_t *p) {
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8U)
        | ((uint32_t)p[2] << 16U)
        | ((uint32_t)p[3] << 24U);
}

image_check_result_t image_check_verify(const uint8_t *base) {
    uint32_t crc;
    uint32_t len;
    uint32_t computed;

    if (base == 0) {
        return IMAGE_CHECK_BAD;
    }
    crc = read_le32_unaligned(base + 0x1CU);
    len = read_le32_unaligned(base + 0x20U);
    if (crc == 0UL && len == 0UL) {
        return IMAGE_CHECK_UNSTAMPED;
    }
    if (len < 0x200UL || len > APP_FLASH_MAX_LEN || (len & 3UL) != 0UL) {
        return IMAGE_CHECK_BAD;
    }
    computed = hw_crc32_mpeg2_words((const uint32_t *)(const void *)base, len >> 2U, 7U, 8U);
    if (computed != crc) {
        return IMAGE_CHECK_BAD;
    }
    return IMAGE_CHECK_OK;
}
