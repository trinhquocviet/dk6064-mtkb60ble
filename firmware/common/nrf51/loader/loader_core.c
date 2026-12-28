#include "loader_core.h"

#include <stddef.h>
#include <string.h>

#define HELLO_LEN 4U
#define DATA_HDR_LEN 2U
#define RAM_LOW 0x20002080UL
#define RAM_END 0x20004000UL
#define MIN_IMAGE_LEN 192UL
#define ERASED_WORD 0xFFFFFFFFUL

static const uint8_t s_hello[HELLO_LEN] = { 'M', 'R', 'D', 'L' };

uint32_t loader_crc32(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t i;
    uint8_t bit;

    for (i = 0UL; i < len; ++i) {
        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit) {
            crc = (crc >> 1U) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
        }
    }
    return ~crc;
}

uint16_t loader_crc16(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFUL;
    uint32_t i;
    uint8_t bit;

    for (i = 0UL; i < len; ++i) {
        crc ^= (uint32_t)data[i] << 8U;
        for (bit = 0U; bit < 8U; ++bit) {
            crc = ((crc & 0x8000UL) != 0UL) ? ((crc << 1U) ^ 0x1021UL) : (crc << 1U);
        }
    }
    return (uint16_t)(crc & 0xFFFFUL);
}

static bool header_valid(const radio_image_header_t *h) {
    return h->magic == RADIO_IMAGE_MAGIC
        && h->header_crc32 == loader_crc32((const uint8_t *)h, (uint32_t)sizeof(*h) - 4UL);
}

static bool size_valid(uint32_t len) {
    return len >= MIN_IMAGE_LEN && len <= RADIO_APP_MAX && (len & 3UL) == 0UL;
}

static const radio_image_record_t *record(const loader_t *ld) {
    return (const radio_image_record_t *)(const void *)ld->ops->flash(RADIO_RECORD_ADDR);
}

uint8_t loader_image_state(const loader_t *ld) {
    const radio_image_record_t *r = record(ld);

    if (!header_valid(&r->header) || r->header.board != ld->board || !size_valid(r->header.length)) {
        return RADIO_STATE_NONE;
    }
    if (r->confirmed == RADIO_CONFIRM_MAGIC) {
        return RADIO_STATE_CONFIRMED;
    }
    return (r->trial[RADIO_TRIAL_MAX - 1U] == ERASED_WORD) ? RADIO_STATE_TRIAL : RADIO_STATE_REJECTED;
}

bool loader_can_boot(const loader_t *ld) {
    uint8_t state = loader_image_state(ld);

    return state == RADIO_STATE_TRIAL || state == RADIO_STATE_CONFIRMED;
}

static void write_record_word(const loader_t *ld, uint32_t offset, uint32_t value) {
    ld->ops->write_words(RADIO_RECORD_ADDR + offset, &value, 1UL);
}

void loader_confirm(const loader_t *ld) {
    uint8_t state = loader_image_state(ld);

    if (state == RADIO_STATE_TRIAL || state == RADIO_STATE_REJECTED) {
        write_record_word(ld, (uint32_t)offsetof(radio_image_record_t, confirmed), RADIO_CONFIRM_MAGIC);
    }
}

void loader_note_boot(const loader_t *ld, bool woke_up) {
    const radio_image_record_t *r = record(ld);
    uint32_t i;

    if (woke_up || loader_image_state(ld) != RADIO_STATE_TRIAL) {
        return;
    }
    for (i = 0UL; i < RADIO_TRIAL_MAX; ++i) {
        if (r->trial[i] == ERASED_WORD) {
            write_record_word(ld, (uint32_t)offsetof(radio_image_record_t, trial) + (i * 4UL), 0UL);
            return;
        }
    }
}

loader_wake_mode_t loader_power_down_wake_mode(bool wk_high) {
    return wk_high ? LOADER_WAKE_UART_LOW : LOADER_WAKE_WK_HIGH;
}

void loader_init(loader_t *ld, const loader_ops_t *ops, uint8_t board) {
    memset(ld, 0, sizeof(*ld));
    ld->ops = ops;
    ld->board = board;
}

static void reply(const loader_t *ld, uint8_t type, const uint8_t *payload, uint8_t len) {
    uint8_t out[LOADER_FRAME_OVERHEAD + 8U];
    uint16_t crc;

    out[0] = LOADER_FRAME_START;
    out[1] = len;
    out[2] = (uint8_t)(type | LOADER_REPLY_FLAG);
    memcpy(&out[3], payload, len);
    crc = loader_crc16(&out[1], (uint32_t)len + 2UL);
    out[3U + len] = (uint8_t)(crc & 0xFFU);
    out[4U + len] = (uint8_t)(crc >> 8U);
    ld->ops->send(out, (uint8_t)(len + LOADER_FRAME_OVERHEAD));
}

static void reply_status(const loader_t *ld, uint8_t type, uint8_t status) {
    reply(ld, type, &status, 1U);
}

static void on_hello(loader_t *ld, const uint8_t *p, uint8_t len) {
    const radio_image_header_t *h = &record(ld)->header;
    uint8_t out[7];

    if (len != HELLO_LEN || memcmp(p, s_hello, HELLO_LEN) != 0) {
        return;
    }
    ld->greeted = true;
    out[0] = LOADER_OK;
    out[1] = LOADER_VERSION;
    out[2] = ld->board;
    out[3] = loader_image_state(ld);
    memcpy(&out[4], h->version, 3U);
    reply(ld, LOADER_MSG_HELLO, out, (uint8_t)sizeof(out));
}

static uint8_t begin(loader_t *ld, const uint8_t *p, uint8_t len) {
    radio_image_header_t h;

    if (len != sizeof(h)) {
        return LOADER_ERR_HEADER;
    }
    memcpy(&h, p, sizeof(h));
    if (!header_valid(&h)) {
        return LOADER_ERR_HEADER;
    }
    if (h.board != ld->board) {
        return LOADER_ERR_BOARD;
    }
    if (!size_valid(h.length)) {
        return LOADER_ERR_SIZE;
    }
    ld->ops->erase_page(RADIO_RECORD_ADDR);
    ld->header = h;
    ld->next = 0UL;
    ld->active = true;
    return LOADER_OK;
}

static uint8_t store_block(loader_t *ld, const uint8_t *data, uint32_t offset, uint32_t len) {
    uint32_t words[LOADER_BLOCK_MAX / 4U];
    uint32_t addr = RADIO_APP_BASE + offset;
    uint32_t page = (addr + RADIO_FLASH_PAGE - 1UL) & ~(RADIO_FLASH_PAGE - 1UL);

    if (offset == ld->next) {
        if (page < addr + len) {
            ld->ops->erase_page(page);
        }
        memcpy(words, data, len);
        ld->ops->write_words(addr, words, len / 4UL);
    } else if (offset + len != ld->next) {
        return LOADER_ERR_SEQUENCE;
    }
    if (memcmp(ld->ops->flash(addr), data, len) != 0) {
        return LOADER_ERR_FLASH;
    }
    ld->next = offset + len;
    return LOADER_OK;
}

static void on_data(loader_t *ld, const uint8_t *p, uint8_t len) {
    uint8_t out[3];
    uint8_t status = LOADER_ERR_SEQUENCE;

    if (ld->active && len > DATA_HDR_LEN && ((len - DATA_HDR_LEN) & 3U) == 0U) {
        uint32_t offset = ((uint32_t)p[0] | ((uint32_t)p[1] << 8U)) * 4UL;
        uint32_t size = (uint32_t)len - DATA_HDR_LEN;

        status = (offset + size <= ld->header.length) ? store_block(ld, &p[DATA_HDR_LEN], offset, size)
                                                      : LOADER_ERR_SIZE;
    }
    out[0] = status;
    out[1] = (uint8_t)((ld->next / 4UL) & 0xFFUL);
    out[2] = (uint8_t)((ld->next / 4UL) >> 8U);
    reply(ld, LOADER_MSG_DATA, out, (uint8_t)sizeof(out));
}

static uint8_t finish(loader_t *ld) {
    const uint8_t *app = ld->ops->flash(RADIO_APP_BASE);
    uint32_t vec[2];

    if (!ld->active) {
        return loader_can_boot(ld) ? LOADER_OK : LOADER_ERR_SEQUENCE;
    }
    if (ld->next != ld->header.length) {
        return LOADER_ERR_SEQUENCE;
    }
    if (loader_crc32(app, ld->header.length) != ld->header.crc32) {
        return LOADER_ERR_CRC;
    }
    memcpy(vec, app, sizeof(vec));
    if (vec[0] <= RAM_LOW || vec[0] > RAM_END || (vec[0] & 7UL) != 0UL || (vec[1] & 1UL) == 0UL
     || vec[1] <= RADIO_APP_BASE || vec[1] >= RADIO_APP_BASE + ld->header.length) {
        return LOADER_ERR_VECTORS;
    }
    ld->active = false;
    ld->ops->write_words(RADIO_RECORD_ADDR, (const uint32_t *)(const void *)&ld->header,
                         (uint32_t)(sizeof(ld->header) / 4U));
    return loader_can_boot(ld) ? LOADER_OK : LOADER_ERR_FLASH;
}

static void handle(loader_t *ld, uint8_t type, const uint8_t *p, uint8_t len) {
    if (type == LOADER_MSG_HELLO) {
        on_hello(ld, p, len);
        return;
    }
    if (!ld->greeted) {
        return;
    }
    switch (type) {
        case LOADER_MSG_BEGIN:
            reply_status(ld, type, begin(ld, p, len));
            break;
        case LOADER_MSG_DATA:
            on_data(ld, p, len);
            break;
        case LOADER_MSG_END:
            reply_status(ld, type, finish(ld));
            break;
        case LOADER_MSG_BOOT:
            ld->boot_requested = loader_can_boot(ld);
            reply_status(ld, type, ld->boot_requested ? LOADER_OK : LOADER_ERR_NO_IMAGE);
            break;
        default:
            break;
    }
}

void loader_drop_partial(loader_t *ld) {
    ld->len = 0U;
}

bool loader_feed(loader_t *ld, uint8_t byte) {
    uint8_t n;
    uint16_t crc;

    if (ld->len == 0U && byte != LOADER_FRAME_START) {
        return false;
    }
    if (ld->len == 1U && byte > LOADER_PAYLOAD_MAX) {
        ld->len = 0U;
        return false;
    }
    ld->buf[ld->len] = byte;
    ld->len++;
    if (ld->len < 2U || ld->len < ld->buf[1] + LOADER_FRAME_OVERHEAD) {
        return false;
    }
    n = ld->buf[1];
    ld->len = 0U;
    crc = loader_crc16(&ld->buf[1], (uint32_t)n + 2UL);
    if (ld->buf[3U + n] != (uint8_t)(crc & 0xFFU) || ld->buf[4U + n] != (uint8_t)(crc >> 8U)) {
        return false;
    }
    handle(ld, ld->buf[2], &ld->buf[3], n);
    return true;
}
