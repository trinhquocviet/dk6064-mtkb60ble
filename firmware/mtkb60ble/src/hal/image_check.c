#include "hal/image_check.h"

/* Nibble table: small (64 B) and ~25 ms for a 25 KB image at 16 MHz HSI */
static const uint32_t s_crc_nibble[16] = {
    0x00000000UL, 0x04C11DB7UL, 0x09823B6EUL, 0x0D4326D9UL,
    0x130476DCUL, 0x17C56B6BUL, 0x1A864DB2UL, 0x1E475005UL,
    0x2608EDB8UL, 0x22C9F00FUL, 0x2F8AD6D6UL, 0x2B4BCB61UL,
    0x350C9B64UL, 0x31CD86D3UL, 0x3C8EA00AUL, 0x384FBDBDUL
};

uint32_t image_crc32_mpeg2(uint32_t crc, const uint8_t *data, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) {
        crc ^= ((uint32_t)data[i]) << 24;
        crc = (crc << 4) ^ s_crc_nibble[crc >> 28];
        crc = (crc << 4) ^ s_crc_nibble[crc >> 28];
    }
    return crc;
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

image_check_result_t image_check_verify(const uint8_t *image) {
    uint32_t stored_crc = read_le32(image + IMAGE_STAMP_CRC_OFFSET);
    uint32_t len = read_le32(image + IMAGE_STAMP_LEN_OFFSET);

    if (len == 0U && stored_crc == 0U) {
        return IMAGE_CHECK_UNSTAMPED;
    }
    if (len < IMAGE_MIN_LEN || len > IMAGE_MAX_LEN || (len & 3U) != 0U) {
        return IMAGE_CHECK_BAD;
    }

    static const uint8_t zeros[8] = { 0 };
    uint32_t crc = 0xFFFFFFFFUL;
    crc = image_crc32_mpeg2(crc, image, IMAGE_STAMP_CRC_OFFSET);
    crc = image_crc32_mpeg2(crc, zeros, sizeof(zeros));
    crc = image_crc32_mpeg2(crc, image + IMAGE_STAMP_CRC_OFFSET + 8U, len - (IMAGE_STAMP_CRC_OFFSET + 8U));
    return (crc == stored_crc) ? IMAGE_CHECK_OK : IMAGE_CHECK_BAD;
}
