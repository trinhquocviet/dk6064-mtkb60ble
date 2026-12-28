#ifndef UART_PROTO_H
#define UART_PROTO_H

#include "nrf51_common.h"

#include <stdbool.h>
#include <stdint.h>

#define UART_RX_RING_SIZE 128U
#define UART_TX_RING_SIZE 64U
#define UART_NAME_FRAME_LEN (BLE_NAME_MAX + 4U)
#define UART_FRAME_MAX_LEN UART_NAME_FRAME_LEN
#define UART_PARSER_STALE_TICKS 25UL

typedef enum {
    UART_MSG_NONE = 0,
    UART_MSG_KEYBOARD,
    UART_MSG_CONSUMER,
    UART_MSG_SYSTEM,
    UART_MSG_BATTERY,
    UART_MSG_UNPAIR,
    UART_MSG_SET_CH,
    UART_MSG_QUERY_MODE,
    UART_MSG_PAIR,
    UART_MSG_RF_24G,
    UART_MSG_SLEEP,
    UART_MSG_BLE_NAME,
    UART_MSG_RADIO_UPDATE,
    UART_MSG_IDLE_MODE
} uart_cmd_type_t;

typedef struct {
    uint8_t type;
    uint8_t mods;
    uint8_t keys[6];
    uint16_t usage16;
    uint8_t battery_pct;
    uint8_t channel;
    uint8_t radio_op;
    bool idle_relaxed;
    bool name_set;
    uint8_t name[BLE_NAME_MAX];
} uart_cmd_t;

typedef struct {
    uint8_t buf[UART_FRAME_MAX_LEN];
    uint8_t len;
    uint8_t expected_len;
    uint32_t last_rx_tick;
    uint32_t ok_frames;
    uint32_t resyncs;
    uint32_t bad_frames;
    uint32_t ignored_cmds;
    uint32_t dfu_rejected;
} uart_parser_t;

void uart_proto_parser_init(uart_parser_t *p);
bool uart_proto_parser_feed(uart_parser_t *p, uint8_t byte, uart_cmd_t *out);
bool uart_proto_parser_feed_tick(uart_parser_t *p, uint8_t byte, uint32_t now_ticks, uart_cmd_t *out);
bool uart_proto_parser_expire(uart_parser_t *p, uint32_t now_ticks);
bool uart_proto_parser_is_idle(const uart_parser_t *p);

void uart_proto_init(void);
void uart_proto_deinit(void);
bool uart_proto_is_inited(void);
bool uart_proto_is_idle(void);
bool uart_proto_is_suspended(void);
uint32_t uart_proto_overrun_count(void);
void uart_proto_expire_stale(uint32_t now_ticks);
void uart_proto_service_idle(uint32_t now_ticks);
void uart_proto_on_rx_sense(void);
bool uart_proto_pop_cmd(uart_cmd_t *out);
bool uart_proto_write(const uint8_t *data, uint16_t len);
bool uart_proto_send_caps(bool on);
bool uart_proto_send_link_ready(uint8_t ch);
bool uart_proto_send_mode(uint8_t ch);
bool uart_proto_send_ble_name(const uint8_t name[BLE_NAME_MAX]);
bool uart_proto_send_radio_info(uint8_t image_state);
void UART0_IRQHandler(void);

#ifdef HOST_TEST
void uart_proto_test_reset(void);
void uart_proto_test_inject_rx(const uint8_t *data, uint16_t len);
uint16_t uart_proto_test_take_tx(uint8_t *out, uint16_t cap);
bool uart_proto_test_is_hw_enabled(void);
const uart_parser_t *uart_proto_test_parser(void);
void uart_proto_test_set_rx_line(bool low);
void uart_proto_test_inject_overrun(void);
#endif

#endif
