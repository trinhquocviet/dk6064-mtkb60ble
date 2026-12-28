#ifndef PROTOCOL_BLE_BRIDGE_H
#define PROTOCOL_BLE_BRIDGE_H

#include <stdbool.h>
#include <stdint.h>

#define BLE_BRIDGE_FIFO_CAP        32U
#define BLE_RECONNECT_T_RECONNECT_MS 1200UL
#define BLE_RECONNECT_TIMEOUT_MS   3000UL
#define BLE_RECONNECT_PACE_MS      12UL
#define BLE_QUERY_MIN_INTERVAL_MS  1000UL
#define BLE_BRIDGE_CMD_RF24_MODE   0x05U
#define BLE_BRIDGE_MODE_RF24       3U
#define BLE_BRIDGE_NAME_MAX        16U
#define BLE_BRIDGE_NAME_OP_READ    0x00U
#define BLE_BRIDGE_NAME_OP_SET     0x01U
#define BLE_BRIDGE_RADIO_INFO_LEN  5U
#define BLE_BRIDGE_RADIO_OP_INFO   0x00U
#define BLE_BRIDGE_RADIO_OP_ENTER  0x01U
#define BLE_BRIDGE_RADIO_OP_CONFIRM 0x02U
#define BLE_BRIDGE_RADIO_OP_KEY    0xA5U
#define BLE_BRIDGE_CMD_IDLE_MODE   0x15U
#define BLE_BRIDGE_IDLE_KEY        0xA5U
#define BLE_BRIDGE_RX_FRAME_MAX    (BLE_BRIDGE_NAME_MAX + 3U)

typedef enum {
    BLE_EV_KEY_DOWN = 1U,
    BLE_EV_KEY_UP = 2U,
    BLE_EV_MODS = 3U,
    BLE_EV_CONS = 4U,
    BLE_EV_SYS = 5U
} ble_bridge_ev_type_t;

typedef struct __attribute__((packed)) {
    uint8_t type;
    uint8_t mods;
    uint16_t code;
} ble_bridge_ev_t;

typedef struct {
    ble_bridge_ev_t q[BLE_BRIDGE_FIFO_CAP];
    uint8_t q_head;
    uint8_t q_len;
    bool reconnecting;
    bool link_confirmed;
    uint32_t start_ms;
    uint32_t ready_ms;
    uint32_t last_replay_ms;
    bool have_replay_ts;
    bool wait_link_only;
    uint8_t shadow_mods;
    uint8_t shadow_keys[6];
    uint16_t shadow_cons;
    uint16_t shadow_sys;
    uint8_t replay_mods;
    uint8_t replay_keys[6];
    uint16_t replay_cons;
    uint16_t replay_sys;
    bool caps_on;
    uint8_t ble_channel;
    bool rf24_mode;
    uint8_t rx_buf[BLE_BRIDGE_RX_FRAME_MAX];
    uint8_t rx_len;
    bool rx_in_frame;
    uint32_t rx_resyncs;
    uint32_t overflow_drops;
    uint32_t timeout_flushes;
    bool query_pending;
    bool query_sent;
    uint32_t query_last_ms;
    bool name_known;
    uint8_t name[BLE_BRIDGE_NAME_MAX];
    bool radio_info_known;
    uint8_t radio_info[BLE_BRIDGE_RADIO_INFO_LEN];
} ble_bridge_state_t;

typedef struct {
    bool caps_changed;
    bool caps_on;
    bool ble_status_hint;
    bool rf24_ack;
    uint8_t ble_channel;
} ble_rx_event_t;

void ble_bridge_init(ble_bridge_state_t *st);
bool ble_bridge_send_keyboard(uint8_t mods, const uint8_t keys[6]);
bool ble_bridge_send_consumer(uint16_t usage);
bool ble_bridge_send_system(uint16_t usage);
bool ble_bridge_send_battery(uint8_t pct);
bool ble_bridge_send_cmd(uint8_t cmd);
bool ble_bridge_send_rf24_mode(void);
bool ble_bridge_rf24_mode(const ble_bridge_state_t *st);
void ble_bridge_set_rf24_mode(ble_bridge_state_t *st, bool rf24);
bool ble_bridge_send_query(void);
bool ble_bridge_request_name(ble_bridge_state_t *st, uint8_t op, const uint8_t name[BLE_BRIDGE_NAME_MAX]);
bool ble_bridge_request_radio(ble_bridge_state_t *st, uint8_t op);
bool ble_bridge_send_idle_mode(bool relaxed);
void ble_bridge_set_muted(bool muted);
void ble_bridge_rx_reset(ble_bridge_state_t *st);
void ble_bridge_flush_empty(void);
uint32_t ble_bridge_tx_frames(void);

void ble_bridge_reconnect_cancel(ble_bridge_state_t *st);
void ble_bridge_reconnect_begin(ble_bridge_state_t *st, uint32_t now_ms, uint16_t wait_ms);
void ble_bridge_queue_push_report(
    ble_bridge_state_t *st,
    uint8_t mods,
    const uint8_t keys[6],
    uint16_t cons,
    uint16_t sys
);
bool ble_bridge_queue_pump(ble_bridge_state_t *st, uint32_t now_ms, bool link_ready);
bool ble_bridge_is_reconnecting(const ble_bridge_state_t *st);
uint8_t ble_bridge_queue_len(const ble_bridge_state_t *st);

bool ble_bridge_poll_rx(ble_bridge_state_t *st, ble_rx_event_t *ev);
bool ble_bridge_caps_on(const ble_bridge_state_t *st);
void ble_bridge_request_query(ble_bridge_state_t *st);
bool ble_bridge_query_pump(ble_bridge_state_t *st, uint32_t now_ms, bool ble_active);

#ifdef HOST_TEST
void ble_bridge_test_reset_stats(void);
#endif

#endif
