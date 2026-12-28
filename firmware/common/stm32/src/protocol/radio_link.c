#include "protocol/radio_link.h"
#include "hal/uart_ble.h"

#include <string.h>

static const uint8_t s_hello[4] = { 'M', 'R', 'D', 'L' };

static uint16_t frame_crc(const uint8_t *data, uint8_t len) {
    uint32_t crc = 0xFFFFUL;
    uint8_t i;
    uint8_t bit;

    for (i = 0U; i < len; ++i) {
        crc ^= (uint32_t)data[i] << 8U;
        for (bit = 0U; bit < 8U; ++bit) {
            crc = ((crc & 0x8000UL) != 0UL) ? ((crc << 1U) ^ 0x1021UL) : (crc << 1U);
        }
    }
    return (uint16_t)(crc & 0xFFFFUL);
}

static bool write_frame(uint8_t type, const uint8_t *payload, uint8_t len) {
    uint8_t out[RADIO_LINK_PAYLOAD_MAX + RADIO_LINK_OVERHEAD];
    uint16_t crc;

    out[0] = RADIO_LINK_FRAME_START;
    out[1] = len;
    out[2] = type;
    memcpy(&out[3], payload, len);
    crc = frame_crc(&out[1], (uint8_t)(len + 2U));
    out[3U + len] = (uint8_t)(crc & 0xFFU);
    out[4U + len] = (uint8_t)(crc >> 8U);
    return uart_ble_write(out, (uint16_t)(len + RADIO_LINK_OVERHEAD));
}

void radio_link_start(radio_link_t *link, uint32_t now_ms) {
    memset(link, 0, sizeof(*link));
    link->state = (uint8_t)RADIO_LINK_OPENING;
    link->waiting_for = RADIO_LINK_MSG_HELLO;
    link->hello_ms = now_ms;
    link->host_ms = now_ms;
}

void radio_link_stop(radio_link_t *link) {
    memset(link, 0, sizeof(*link));
}

bool radio_link_active(const radio_link_t *link) {
    return link->state != (uint8_t)RADIO_LINK_OFF;
}

bool radio_link_send(radio_link_t *link, uint8_t type, const uint8_t *payload, uint8_t len) {
    if (link->state != (uint8_t)RADIO_LINK_OPEN || type <= RADIO_LINK_MSG_HELLO || type > RADIO_LINK_MSG_LAST
     || len > RADIO_LINK_PAYLOAD_MAX) {
        return false;
    }
    link->waiting_for = type;
    link->answer_type = 0U;
    link->answer_len = 0U;
    return write_frame(type, payload, len);
}

void radio_link_note_host(radio_link_t *link, uint32_t now_ms) {
    link->host_ms = now_ms;
}

static void take_frame(radio_link_t *link) {
    uint8_t len = link->rx_buf[1];
    uint16_t crc = frame_crc(&link->rx_buf[1], (uint8_t)(len + 2U));

    if (link->rx_buf[3U + len] != (uint8_t)(crc & 0xFFU) || link->rx_buf[4U + len] != (uint8_t)(crc >> 8U)
     || link->waiting_for == 0U || link->rx_buf[2] != (link->waiting_for | RADIO_LINK_REPLY_FLAG)) {
        return;
    }
    link->answer_type = link->waiting_for;
    link->answer_len = len;
    memcpy(link->answer, &link->rx_buf[3], len);
    link->waiting_for = 0U;
    link->state = (uint8_t)RADIO_LINK_OPEN;
}

static void feed(radio_link_t *link, uint8_t byte) {
    if (link->rx_len == 0U && byte != RADIO_LINK_FRAME_START) {
        return;
    }
    if (link->rx_len == 1U && byte > RADIO_LINK_ANSWER_MAX) {
        link->rx_len = 0U;
        return;
    }
    link->rx_buf[link->rx_len] = byte;
    link->rx_len++;
    if (link->rx_len >= 2U && link->rx_len == link->rx_buf[1] + RADIO_LINK_OVERHEAD) {
        link->rx_len = 0U;
        take_frame(link);
    }
}

bool radio_link_poll(radio_link_t *link, uint32_t now_ms) {
    uint8_t b;

    if ((now_ms - link->host_ms) >= RADIO_LINK_HOST_TIMEOUT_MS) {
        return false;
    }
    if (link->rx_len != 0U && (now_ms - link->rx_ms) >= RADIO_LINK_GAP_MS) {
        link->rx_len = 0U;
    }
    while (uart_ble_read_byte(&b)) {
        link->rx_ms = now_ms;
        feed(link, b);
    }
    if (link->state == (uint8_t)RADIO_LINK_OPENING && (now_ms - link->hello_ms) >= RADIO_LINK_HELLO_MS) {
        link->hello_ms = now_ms;
        (void)write_frame(RADIO_LINK_MSG_HELLO, s_hello, (uint8_t)sizeof(s_hello));
    }
    return true;
}
