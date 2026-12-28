#ifndef LOADER_CORE_H
#define LOADER_CORE_H

#include "radio_image.h"

#include <stdbool.h>
#include <stdint.h>

#define LOADER_VERSION 3U
#define LOADER_FRAME_START 0xFBU
#define LOADER_PAYLOAD_MAX 26U
#define LOADER_FRAME_OVERHEAD 5U
#define LOADER_FRAME_MAX (LOADER_PAYLOAD_MAX + LOADER_FRAME_OVERHEAD)
#define LOADER_BLOCK_MAX 24U
#define LOADER_REPLY_FLAG 0x80U

#define LOADER_MSG_HELLO 0x01U
#define LOADER_MSG_BEGIN 0x02U
#define LOADER_MSG_DATA 0x03U
#define LOADER_MSG_END 0x04U
#define LOADER_MSG_BOOT 0x05U

#define LOADER_OK 0U
#define LOADER_ERR_HEADER 1U
#define LOADER_ERR_BOARD 2U
#define LOADER_ERR_SIZE 3U
#define LOADER_ERR_SEQUENCE 4U
#define LOADER_ERR_CRC 5U
#define LOADER_ERR_VECTORS 6U
#define LOADER_ERR_FLASH 7U
#define LOADER_ERR_NO_IMAGE 8U

typedef struct {
    void (*send)(const uint8_t *data, uint8_t len);
    void (*erase_page)(uint32_t addr);
    void (*write_words)(uint32_t addr, const uint32_t *src, uint32_t words);
    const uint8_t *(*flash)(uint32_t addr);
} loader_ops_t;

typedef struct {
    const loader_ops_t *ops;
    uint8_t board;
    uint8_t buf[LOADER_FRAME_MAX];
    uint8_t len;
    bool greeted;
    bool active;
    bool boot_requested;
    uint32_t next;
    radio_image_header_t header;
} loader_t;

uint32_t loader_crc32(const uint8_t *data, uint32_t len);
uint16_t loader_crc16(const uint8_t *data, uint32_t len);

void loader_init(loader_t *ld, const loader_ops_t *ops, uint8_t board);
bool loader_feed(loader_t *ld, uint8_t byte);
void loader_drop_partial(loader_t *ld);

typedef enum {
    LOADER_WAKE_WK_HIGH = 0,
    LOADER_WAKE_UART_LOW = 1
} loader_wake_mode_t;

uint8_t loader_image_state(const loader_t *ld);
bool loader_can_boot(const loader_t *ld);
void loader_confirm(const loader_t *ld);
void loader_note_boot(const loader_t *ld, bool woke_up);
loader_wake_mode_t loader_power_down_wake_mode(bool wk_high);

#endif
