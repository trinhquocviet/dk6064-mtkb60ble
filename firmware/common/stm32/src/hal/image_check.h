#ifndef HAL_IMAGE_CHECK_H
#define HAL_IMAGE_CHECK_H

#include <stdint.h>

typedef enum {
    IMAGE_CHECK_OK = 0,
    IMAGE_CHECK_UNSTAMPED = 1,
    IMAGE_CHECK_BAD = 2
} image_check_result_t;

uint32_t hw_crc32_mpeg2_words(const uint32_t *words, uint32_t word_count, uint32_t skip_idx_a, uint32_t skip_idx_b);
image_check_result_t image_check_verify(const uint8_t *base);

#endif
