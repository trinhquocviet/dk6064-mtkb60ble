#ifndef PROTOCOL_RADIO_LINK_H
#define PROTOCOL_RADIO_LINK_H

#include <stdbool.h>
#include <stdint.h>

#define RADIO_LINK_FRAME_START 0xFBU
#define RADIO_LINK_PAYLOAD_MAX 26U
#define RADIO_LINK_ANSWER_MAX 16U
#define RADIO_LINK_OVERHEAD 5U
#define RADIO_LINK_MSG_HELLO 0x01U
#define RADIO_LINK_MSG_LAST 0x05U
#define RADIO_LINK_REPLY_FLAG 0x80U
#define RADIO_LINK_HELLO_MS 8UL
#define RADIO_LINK_GAP_MS 20UL
#define RADIO_LINK_HOST_TIMEOUT_MS 10000UL

typedef enum {
    RADIO_LINK_OFF = 0,
    RADIO_LINK_OPENING = 1,
    RADIO_LINK_OPEN = 2
} radio_link_state_t;

typedef struct {
    uint8_t state;
    uint8_t waiting_for;
    uint8_t answer_type;
    uint8_t answer_len;
    uint8_t answer[RADIO_LINK_ANSWER_MAX];
    uint8_t rx_buf[RADIO_LINK_ANSWER_MAX + RADIO_LINK_OVERHEAD];
    uint8_t rx_len;
    uint32_t rx_ms;
    uint32_t hello_ms;
    uint32_t host_ms;
} radio_link_t;

void radio_link_start(radio_link_t *link, uint32_t now_ms);
void radio_link_stop(radio_link_t *link);
bool radio_link_active(const radio_link_t *link);
bool radio_link_send(radio_link_t *link, uint8_t type, const uint8_t *payload, uint8_t len);
void radio_link_note_host(radio_link_t *link, uint32_t now_ms);
bool radio_link_poll(radio_link_t *link, uint32_t now_ms);

#endif
