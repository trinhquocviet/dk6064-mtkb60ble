#ifndef RADIO_IMAGE_H
#define RADIO_IMAGE_H

#include <stdint.h>

#define RADIO_LOADER_BASE 0x1B000UL
#define RADIO_LOADER_SIZE 0x1000UL
#define RADIO_APP_BASE 0x1C000UL
#define RADIO_APP_MAX 0x1FC00UL
#define RADIO_RECORD_ADDR 0x3BC00UL
#define RADIO_FLASH_PAGE 1024UL

#define RADIO_IMAGE_MAGIC 0x5544524DUL
#define RADIO_CONFIRM_MAGIC 0x4B4F4F4BUL
#define RADIO_TRIAL_MAX 3U

#define RADIO_GPREGRET_ENTER 0x5BU
#define RADIO_GPREGRET_CONFIRM 0x5CU

#define RADIO_OP_INFO 0x00U
#define RADIO_OP_ENTER 0x01U
#define RADIO_OP_CONFIRM 0x02U
#define RADIO_OP_KEY 0xA5U

#define RADIO_STATE_NONE 0U
#define RADIO_STATE_TRIAL 1U
#define RADIO_STATE_CONFIRMED 2U
#define RADIO_STATE_REJECTED 3U

typedef struct {
    uint32_t magic;
    uint8_t board;
    uint8_t version[3];
    uint32_t length;
    uint32_t crc32;
    uint32_t header_crc32;
} radio_image_header_t;

typedef struct {
    radio_image_header_t header;
    uint32_t confirmed;
    uint32_t trial[RADIO_TRIAL_MAX];
} radio_image_record_t;

#endif
