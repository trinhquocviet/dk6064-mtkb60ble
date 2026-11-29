#ifndef HAL_IMAGE_CHECK_H
#define HAL_IMAGE_CHECK_H

#include <stdint.h>

/* Application image integrity stamp (written by scripts/stamp_image.py after objcopy).
 * Stored in Cortex-M reserved vector slots 7/8 so block 0 of every build differs
 * (forces PlumBootloader to erase Sector 4 at the first UF2 block, see docs/mtkb60ble/flashing.md):
 *   +0x1C  CRC-32/MPEG-2 (poly 0x04C11DB7, init 0xFFFFFFFF, no reflect, no xorout)
 *          over image bytes [0, len) with bytes 0x1C..0x23 treated as 0x00
 *   +0x20  image length in bytes (multiple of 4)
 */
#define IMAGE_STAMP_CRC_OFFSET  0x1CU
#define IMAGE_STAMP_LEN_OFFSET  0x20U
#define IMAGE_MIN_LEN           0x0200U
#define IMAGE_MAX_LEN           0x10000U /* Sector 4 only (64 KB) */

typedef enum {
    IMAGE_CHECK_OK = 0,
    IMAGE_CHECK_UNSTAMPED = 1, /* len word == 0: SWD/ELF debug image, check skipped */
    IMAGE_CHECK_BAD = 2
} image_check_result_t;

uint32_t image_crc32_mpeg2(uint32_t crc, const uint8_t *data, uint32_t len);
image_check_result_t image_check_verify(const uint8_t *image);

#endif /* HAL_IMAGE_CHECK_H */
