#include "loader_core.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define FLASH_LOW RADIO_LOADER_BASE
#define FLASH_LEN 0x21000U
#define BOARD 9U

static uint32_t s_mem[FLASH_LEN / 4U];
static uint8_t s_tx[64];
static uint8_t s_tx_len;
static uint32_t s_erases;
static uint32_t s_budget;
static loader_t s_ld;
static uint8_t s_app[3000];
static radio_image_header_t s_head;

static void mock_send(const uint8_t *data, uint8_t len) {
    assert(len <= sizeof(s_tx));
    memcpy(s_tx, data, len);
    s_tx_len = len;
}

static bool spend(void) {
    if (s_budget == 0UL) {
        return false;
    }
    s_budget--;
    return true;
}

static void mock_erase(uint32_t addr) {
    assert(addr >= RADIO_APP_BASE && addr <= RADIO_RECORD_ADDR && addr % RADIO_FLASH_PAGE == 0UL);
    if (spend()) {
        memset((uint8_t *)s_mem + (addr - FLASH_LOW), 0xFF, RADIO_FLASH_PAGE);
        s_erases++;
    }
}

static void mock_write(uint32_t addr, const uint32_t *src, uint32_t words) {
    uint32_t i;

    assert(addr >= RADIO_APP_BASE && addr + (words * 4UL) <= RADIO_RECORD_ADDR + RADIO_FLASH_PAGE);
    for (i = 0UL; i < words; ++i) {
        if (spend()) {
            s_mem[((addr - FLASH_LOW) / 4UL) + i] &= src[i];
        }
    }
}

static const uint8_t *mock_flash(uint32_t addr) {
    assert(addr >= FLASH_LOW && addr < FLASH_LOW + FLASH_LEN);
    return (const uint8_t *)s_mem + (addr - FLASH_LOW);
}

static const loader_ops_t s_ops = { mock_send, mock_erase, mock_write, mock_flash };

static void restart(void) {
    s_budget = 0xFFFFFFFFUL;
    loader_init(&s_ld, &s_ops, BOARD);
}

static uint8_t frame(uint8_t type, const void *payload, uint8_t len, uint8_t *out) {
    uint16_t crc;

    out[0] = LOADER_FRAME_START;
    out[1] = len;
    out[2] = type;
    memcpy(&out[3], payload, len);
    crc = loader_crc16(&out[1], (uint32_t)len + 2UL);
    out[3U + len] = (uint8_t)(crc & 0xFFU);
    out[4U + len] = (uint8_t)(crc >> 8U);
    return (uint8_t)(len + LOADER_FRAME_OVERHEAD);
}

static bool talk(uint8_t type, const void *payload, uint8_t len) {
    uint8_t buf[LOADER_FRAME_MAX];
    uint8_t n = frame(type, payload, len, buf);
    uint8_t i;
    uint16_t crc;

    s_tx_len = 0U;
    for (i = 0U; i < n; ++i) {
        assert(loader_feed(&s_ld, buf[i]) == (i == n - 1U));
    }
    if (s_tx_len == 0U) {
        return false;
    }
    crc = loader_crc16(&s_tx[1], (uint32_t)s_tx[1] + 2UL);
    assert(s_tx[0] == LOADER_FRAME_START && s_tx[2] == (type | LOADER_REPLY_FLAG));
    assert(s_tx_len == s_tx[1] + LOADER_FRAME_OVERHEAD);
    assert(s_tx[s_tx_len - 2U] == (crc & 0xFFU) && s_tx[s_tx_len - 1U] == crc >> 8U);
    return true;
}

static uint8_t ask(uint8_t type, const void *payload, uint8_t len) {
    assert(talk(type, payload, len));
    return s_tx[3];
}

static uint8_t send_block(uint32_t offset, uint32_t len) {
    uint8_t p[LOADER_PAYLOAD_MAX];

    p[0] = (uint8_t)((offset / 4UL) & 0xFFUL);
    p[1] = (uint8_t)((offset / 4UL) >> 8U);
    memcpy(&p[2], &s_app[offset], len);
    return ask(LOADER_MSG_DATA, p, (uint8_t)(len + 2UL));
}

static uint32_t next_offset(void) {
    return ((uint32_t)s_tx[4] | ((uint32_t)s_tx[5] << 8U)) * 4UL;
}

static void seal_header(void) {
    s_head.header_crc32 = loader_crc32((const uint8_t *)&s_head, (uint32_t)offsetof(radio_image_header_t, header_crc32));
}

static void make_image(void) {
    const uint32_t vec[2] = { 0x20004000UL, RADIO_APP_BASE + 0x101UL };
    uint32_t i;

    for (i = 0UL; i < sizeof(s_app); ++i) {
        s_app[i] = (uint8_t)((i * 37UL) ^ (i >> 8U));
    }
    memcpy(s_app, vec, sizeof(vec));
    s_head = (radio_image_header_t){ RADIO_IMAGE_MAGIC, BOARD, { 2U, 4U, 1U }, sizeof(s_app), loader_crc32(s_app, sizeof(s_app)), 0UL };
    seal_header();
}

static uint8_t hello(void) {
    return ask(LOADER_MSG_HELLO, "MRDL", 4U);
}

static uint8_t upload(void) {
    uint32_t off = 0UL;

    if (hello() != LOADER_OK || ask(LOADER_MSG_BEGIN, &s_head, sizeof(s_head)) != LOADER_OK) {
        return 0xFFU;
    }
    while (off < sizeof(s_app)) {
        uint32_t n = sizeof(s_app) - off;
        uint8_t st = send_block(off, (n > LOADER_BLOCK_MAX) ? LOADER_BLOCK_MAX : n);

        if (st != LOADER_OK) {
            return st;
        }
        off = next_offset();
    }
    return ask(LOADER_MSG_END, "", 0U);
}

static void test_crc(void) {
    assert(loader_crc32((const uint8_t *)"123456789", 9U) == 0xCBF43926UL);
    assert(loader_crc16((const uint8_t *)"123456789", 9U) == 0x29B1U);
    assert(sizeof(radio_image_header_t) == 20U && sizeof(radio_image_record_t) == 36U);
}

static void test_empty_and_greeting(void) {
    memset(s_mem, 0xFF, sizeof(s_mem));
    restart();
    assert(!loader_can_boot(&s_ld) && loader_image_state(&s_ld) == RADIO_STATE_NONE);
    assert(!talk(LOADER_MSG_BEGIN, &s_head, sizeof(s_head)) && s_erases == 0UL);
    assert(!talk(LOADER_MSG_HELLO, "MRDX", 4U) && !talk(LOADER_MSG_BOOT, "", 0U));
    assert(hello() == LOADER_OK && s_tx[4] == LOADER_VERSION && s_tx[5] == BOARD && s_tx[6] == RADIO_STATE_NONE);
    assert(ask(LOADER_MSG_BOOT, "", 0U) == LOADER_ERR_NO_IMAGE && !s_ld.boot_requested);
    assert(ask(LOADER_MSG_END, "", 0U) == LOADER_ERR_SEQUENCE);
    assert(send_block(0UL, 24UL) == LOADER_ERR_SEQUENCE);
    assert(!talk(0x7EU, "", 0U));
}

static void test_framing(void) {
    uint8_t buf[LOADER_FRAME_MAX];
    uint8_t n = frame(LOADER_MSG_HELLO, "MRDL", 4U, buf);
    uint8_t i;

    restart();
    s_tx_len = 0U;
    assert(!loader_feed(&s_ld, 0xFFU) && !loader_feed(&s_ld, 0xFDU) && s_ld.len == 0U);
    assert(!loader_feed(&s_ld, LOADER_FRAME_START) && !loader_feed(&s_ld, 0xF0U) && s_ld.len == 0U);
    for (i = 0U; i < 4U; ++i) {
        (void)loader_feed(&s_ld, buf[i]);
    }
    loader_drop_partial(&s_ld);
    buf[4] ^= 1U;
    for (i = 0U; i < n; ++i) {
        assert(!loader_feed(&s_ld, buf[i]));
    }
    assert(s_tx_len == 0U && !s_ld.greeted && hello() == LOADER_OK);
}

static void test_upload_and_trial(void) {
    uint32_t i;

    make_image();
    memset(s_mem, 0x00, sizeof(s_mem));
    restart();
    s_erases = 0UL;
    assert(upload() == LOADER_OK && s_erases == 4UL);
    assert(memcmp(mock_flash(RADIO_APP_BASE), s_app, sizeof(s_app)) == 0);
    assert(ask(LOADER_MSG_END, "", 0U) == LOADER_OK);
    assert(hello() == LOADER_OK && s_tx[6] == RADIO_STATE_TRIAL && memcmp(&s_tx[7], "\x02\x04\x01", 3U) == 0);
    assert(ask(LOADER_MSG_BOOT, "", 0U) == LOADER_OK && s_ld.boot_requested);

    for (i = 0UL; i < RADIO_TRIAL_MAX; ++i) {
        restart();
        assert(loader_can_boot(&s_ld) && loader_image_state(&s_ld) == RADIO_STATE_TRIAL);
        loader_note_boot(&s_ld, false);
    }
    assert(!loader_can_boot(&s_ld) && loader_image_state(&s_ld) == RADIO_STATE_REJECTED);
    loader_confirm(&s_ld);
    assert(loader_can_boot(&s_ld) && loader_image_state(&s_ld) == RADIO_STATE_CONFIRMED);

    restart();
    assert(upload() == LOADER_OK);
    for (i = 0UL; i < 10UL; ++i) {
        loader_note_boot(&s_ld, true);
        assert(loader_image_state(&s_ld) == RADIO_STATE_TRIAL);
    }
    loader_note_boot(&s_ld, false);
    loader_confirm(&s_ld);
    for (i = 0UL; i < 10UL; ++i) {
        loader_note_boot(&s_ld, false);
        assert(loader_can_boot(&s_ld) && loader_image_state(&s_ld) == RADIO_STATE_CONFIRMED);
    }
}

static void test_rejected_headers(void) {
    make_image();
    restart();
    assert(upload() == LOADER_OK);
    s_erases = 0UL;

    s_head.board = BOARD + 1U;
    seal_header();
    assert(ask(LOADER_MSG_BEGIN, &s_head, sizeof(s_head)) == LOADER_ERR_BOARD);
    s_head.board = BOARD;
    assert(ask(LOADER_MSG_BEGIN, &s_head, sizeof(s_head)) == LOADER_ERR_HEADER);
    assert(ask(LOADER_MSG_BEGIN, &s_head, 8U) == LOADER_ERR_HEADER);
    s_head.length = RADIO_APP_MAX + 4UL;
    seal_header();
    assert(ask(LOADER_MSG_BEGIN, &s_head, sizeof(s_head)) == LOADER_ERR_SIZE);
    s_head.length = 0xFFFFFFFCUL;
    seal_header();
    assert(ask(LOADER_MSG_BEGIN, &s_head, sizeof(s_head)) == LOADER_ERR_SIZE);
    s_head.length = 1001UL;
    seal_header();
    assert(ask(LOADER_MSG_BEGIN, &s_head, sizeof(s_head)) == LOADER_ERR_SIZE);
    assert(s_erases == 0UL && loader_can_boot(&s_ld));
}

static void test_sequence_and_content(void) {
    make_image();
    restart();
    assert(hello() == LOADER_OK && ask(LOADER_MSG_BEGIN, &s_head, sizeof(s_head)) == LOADER_OK);
    assert(!loader_can_boot(&s_ld));
    assert(send_block(24UL, 24UL) == LOADER_ERR_SEQUENCE && next_offset() == 0UL);
    assert(send_block(0UL, 24UL) == LOADER_OK && next_offset() == 24UL);
    s_erases = 0UL;
    assert(send_block(0UL, 24UL) == LOADER_OK && next_offset() == 24UL && s_erases == 0UL);
    s_app[3] ^= 1U;
    assert(send_block(0UL, 24UL) == LOADER_ERR_FLASH && next_offset() == 24UL);
    s_app[3] ^= 1U;
    assert(send_block(24UL, 10UL) == LOADER_ERR_SEQUENCE && next_offset() == 24UL);
    assert(ask(LOADER_MSG_END, "", 0U) == LOADER_ERR_SEQUENCE);

    s_app[2000] ^= 1U;
    assert(upload() == LOADER_ERR_CRC && !loader_can_boot(&s_ld));
    make_image();
    s_app[4] = 0U;
    s_head.crc32 = loader_crc32(s_app, sizeof(s_app));
    seal_header();
    assert(upload() == LOADER_ERR_VECTORS && !loader_can_boot(&s_ld));
    make_image();
    s_head.length = 2976UL;
    s_head.crc32 = loader_crc32(s_app, 2976UL);
    seal_header();
    assert(upload() == LOADER_ERR_SIZE);
}

static void test_largest_image_stays_below_record(void) {
    uint8_t p[LOADER_PAYLOAD_MAX] = { 0 };

    make_image();
    s_head.length = RADIO_APP_MAX;
    seal_header();
    restart();
    assert(hello() == LOADER_OK && ask(LOADER_MSG_BEGIN, &s_head, sizeof(s_head)) == LOADER_OK);
    while (s_ld.next < RADIO_APP_MAX) {
        uint32_t left = RADIO_APP_MAX - s_ld.next;
        uint8_t n = (uint8_t)((left > LOADER_BLOCK_MAX) ? LOADER_BLOCK_MAX : left);

        p[0] = (uint8_t)((s_ld.next / 4UL) & 0xFFUL);
        p[1] = (uint8_t)((s_ld.next / 4UL) >> 8U);
        assert(ask(LOADER_MSG_DATA, p, (uint8_t)(n + 2U)) == LOADER_OK);
    }
    p[0] = (uint8_t)((s_ld.next / 4UL) & 0xFFUL);
    p[1] = (uint8_t)((s_ld.next / 4UL) >> 8U);
    assert(ask(LOADER_MSG_DATA, p, 6U) == LOADER_ERR_SIZE);
    assert(mock_flash(RADIO_RECORD_ADDR)[0] == 0xFFU);
}

static void test_power_loss_at_every_flash_step(void) {
    uint32_t steps;
    uint32_t cut;

    make_image();
    memset(s_mem, 0xFF, sizeof(s_mem));
    restart();
    assert(upload() == LOADER_OK);
    loader_confirm(&s_ld);
    restart();
    s_budget = 1000000UL;
    assert(upload() == LOADER_OK);
    steps = 1000000UL - s_budget;

    for (cut = 0UL; cut <= steps; ++cut) {
        restart();
        s_budget = cut;
        (void)upload();
        restart();
        if (loader_can_boot(&s_ld)) {
            assert(memcmp(mock_flash(RADIO_APP_BASE), s_app, sizeof(s_app)) == 0);
        }
        assert(cut == 0UL || cut == steps || !loader_can_boot(&s_ld));
        assert(upload() == LOADER_OK);
    }
}

static void test_power_down_wake_mode(void) {
    assert(loader_power_down_wake_mode(false) == LOADER_WAKE_WK_HIGH);
    assert(loader_power_down_wake_mode(true) == LOADER_WAKE_UART_LOW);
}

int main(void) {
    test_crc();
    test_empty_and_greeting();
    test_framing();
    test_upload_and_trial();
    test_rejected_headers();
    test_sequence_and_content();
    test_largest_image_stays_below_record();
    test_power_loss_at_every_flash_step();
    test_power_down_wake_mode();
    printf("test_loader: PASS\n");
    return 0;
}
