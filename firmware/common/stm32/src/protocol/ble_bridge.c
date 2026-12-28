#include "protocol/ble_bridge.h"
#include "hal/uart_ble.h"

#include <stddef.h>
#include <string.h>

_Static_assert(sizeof(ble_bridge_ev_t) == 4U, "ble_bridge_ev_t must be 4 bytes");
_Static_assert(sizeof(((ble_bridge_state_t *)0)->q) == 128U, "BLE reconnect FIFO must be 128 bytes");

static uint32_t s_tx_frames = 0UL;
static bool s_muted = false;

static bool send_frame(const uint8_t *frame, uint16_t len) {
    if (s_muted || !uart_ble_write(frame, len)) {
        return false;
    }
    s_tx_frames++;
    return true;
}

static bool contains_key6(const uint8_t keys[6], uint8_t kc) {
    uint8_t i;

    for (i = 0U; i < 6U; ++i) {
        if (keys[i] == kc) {
            return true;
        }
    }
    return false;
}

static void replay_add_key6(uint8_t keys[6], uint8_t kc) {
    uint8_t i;

    if (kc == 0U || contains_key6(keys, kc)) {
        return;
    }
    for (i = 0U; i < 6U; ++i) {
        if (keys[i] == 0U) {
            keys[i] = kc;
            return;
        }
    }
}

static void replay_del_key6(uint8_t keys[6], uint8_t kc) {
    uint8_t i;

    for (i = 0U; i < 6U; ++i) {
        if (keys[i] == kc) {
            keys[i] = 0U;
        }
    }
}

static void compact_queue_head(ble_bridge_state_t *st) {
    if (st->q_head > 0U) {
        uint8_t rem = (st->q_len > st->q_head) ? (uint8_t)(st->q_len - st->q_head) : 0U;
        if (rem > 0U) {
            memmove(&st->q[0], &st->q[st->q_head], (size_t)rem * sizeof(ble_bridge_ev_t));
        }
        st->q_head = 0U;
        st->q_len = rem;
    }
}

static void remove_queue_idx(ble_bridge_state_t *st, uint8_t idx) {
    uint8_t rem;

    if (idx >= st->q_len) {
        return;
    }
    rem = (uint8_t)(st->q_len - idx - 1U);
    if (rem > 0U) {
        memmove(&st->q[idx], &st->q[idx + 1U], (size_t)rem * sizeof(ble_bridge_ev_t));
    }
    st->q_len--;
}

static bool ev_is_release(const ble_bridge_ev_t *ev) {
    if (ev->type == BLE_EV_KEY_UP) {
        return true;
    }
    if (ev->type == BLE_EV_MODS) {
        return ev->mods == 0U;
    }
    if (ev->type == BLE_EV_CONS || ev->type == BLE_EV_SYS) {
        return ev->code == 0U;
    }
    return false;
}

static bool try_drop_oldest_pair(ble_bridge_state_t *st) {
    uint8_t i;
    uint8_t j;

    for (i = 0U; i < st->q_len; ++i) {
        if (st->q[i].type == BLE_EV_KEY_DOWN) {
            for (j = (uint8_t)(i + 1U); j < st->q_len; ++j) {
                if (st->q[j].type == BLE_EV_KEY_UP && st->q[j].code == st->q[i].code) {
                    remove_queue_idx(st, j);
                    remove_queue_idx(st, i);
                    st->overflow_drops++;
                    return true;
                }
                if (st->q[j].type == BLE_EV_KEY_DOWN && st->q[j].code == st->q[i].code) {
                    break;
                }
            }
        } else if ((st->q[i].type == BLE_EV_CONS || st->q[i].type == BLE_EV_SYS) && st->q[i].code != 0U) {
            for (j = (uint8_t)(i + 1U); j < st->q_len; ++j) {
                if (st->q[j].type == st->q[i].type) {
                    if (st->q[j].code == 0U) {
                        remove_queue_idx(st, j);
                        remove_queue_idx(st, i);
                        st->overflow_drops++;
                        return true;
                    }
                    break;
                }
            }
        } else if (st->q[i].type == BLE_EV_MODS && st->q[i].mods != 0U) {
            bool saw_key = false;
            for (j = (uint8_t)(i + 1U); j < st->q_len; ++j) {
                if (st->q[j].type == BLE_EV_KEY_DOWN || st->q[j].type == BLE_EV_KEY_UP) {
                    saw_key = true;
                }
                if (st->q[j].type == BLE_EV_MODS && st->q[j].mods == 0U && !saw_key) {
                    remove_queue_idx(st, j);
                    remove_queue_idx(st, i);
                    st->overflow_drops++;
                    return true;
                }
                if (st->q[j].type == BLE_EV_MODS) {
                    break;
                }
            }
        }
    }
    return false;
}

static void push_ev(ble_bridge_state_t *st, uint8_t type, uint8_t mods, uint16_t code) {
    ble_bridge_ev_t incoming;
    bool is_rel;

    compact_queue_head(st);
    incoming.type = type;
    incoming.mods = mods;
    incoming.code = code;
    is_rel = ev_is_release(&incoming);

    if ((type == BLE_EV_MODS || type == BLE_EV_CONS || type == BLE_EV_SYS) && st->q_len > 0U) {
        ble_bridge_ev_t *tail = &st->q[st->q_len - 1U];
        if (tail->type == type) {
            bool tail_rel = ev_is_release(tail);
            if (!tail_rel && !is_rel) {
                tail->mods = mods;
                tail->code = code;
                return;
            }
            if (tail_rel && is_rel) {
                return;
            }
        }
    }

    if (st->q_len >= BLE_BRIDGE_FIFO_CAP) {
        if (!try_drop_oldest_pair(st)) {
            if (is_rel) {
                uint8_t i;
                bool removed = false;
                for (i = 0U; i < st->q_len; ++i) {
                    if (!ev_is_release(&st->q[i])) {
                        remove_queue_idx(st, i);
                        st->overflow_drops++;
                        removed = true;
                        break;
                    }
                }
                if (!removed) {
                    remove_queue_idx(st, 0U);
                    st->overflow_drops++;
                }
            } else {
                st->overflow_drops++;
                return;
            }
        }
    }
    st->q[st->q_len] = incoming;
    st->q_len++;
}

static void apply_rx_flag(ble_bridge_state_t *st, ble_rx_event_t *ev, uint8_t flag, uint8_t val) {
    if (flag == 1U) {
        bool next_caps = (val == 1U);
        if (next_caps != st->caps_on || !ev->caps_changed) {
            st->caps_on = next_caps;
            ev->caps_changed = true;
            ev->caps_on = next_caps;
        }
    }
    if (flag == 2U) {
        st->ble_channel = val;
        ev->ble_status_hint = true;
        ev->ble_channel = val;
        st->link_confirmed = true;
    } else if (flag == 3U) {
        if (val == BLE_BRIDGE_MODE_RF24) {
            st->rf24_mode = true;
            ev->rf24_ack = true;
            ev->ble_status_hint = true;
            st->link_confirmed = true;
        } else {
            st->rf24_mode = false;
            st->ble_channel = val;
            ev->ble_channel = val;
        }
    }
}

void ble_bridge_init(ble_bridge_state_t *st) {
    s_tx_frames = 0UL;
    s_muted = false;
    if (st == 0) {
        return;
    }
    memset(st, 0, sizeof(*st));
}

static uint8_t sanitize_ble_mods(uint8_t mods) {
    return (mods >= 0xFDU) ? (uint8_t)(mods & 0x7FU) : mods;
}

static uint8_t sanitize_ble_key(uint8_t kc) {
    return (kc <= 0xA4U) ? kc : 0x00U;
}

static bool ble_cons_usage_valid(uint16_t usage) {
    uint8_t lo = (uint8_t)(usage & 0xFFU);
    uint8_t hi = (uint8_t)((usage >> 8U) & 0xFFU);
    return (usage <= 0x02FFU) && (lo < 0xFDU) && (hi < 0xFDU);
}

static bool ble_sys_usage_valid(uint16_t usage) {
    uint8_t lo = (uint8_t)(usage & 0xFFU);
    uint8_t hi = (uint8_t)((usage >> 8U) & 0xFFU);
    return (usage <= 0x00B7U) && (lo < 0xFDU) && (hi < 0xFDU);
}

bool ble_bridge_send_keyboard(uint8_t mods, const uint8_t keys[6]) {
    uint8_t pkt[11];
    uint8_t i;

    pkt[0] = 0xFDU;
    pkt[1] = 0x00U;
    pkt[2] = sanitize_ble_mods(mods);
    pkt[3] = 0x00U;
    for (i = 0U; i < 6U; ++i) {
        pkt[4U + i] = sanitize_ble_key((keys != 0) ? keys[i] : 0U);
    }
    pkt[10] = 0xFFU;
    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

bool ble_bridge_send_consumer(uint16_t usage) {
    uint8_t pkt[5];

    if (!ble_cons_usage_valid(usage)) {
        return false;
    }
    pkt[0] = 0xFDU;
    pkt[1] = 0x0BU;
    pkt[2] = (uint8_t)(usage & 0xFFU);
    pkt[3] = (uint8_t)((usage >> 8U) & 0xFFU);
    pkt[4] = 0xFFU;
    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

bool ble_bridge_send_system(uint16_t usage) {
    uint8_t pkt[5];

    if (!ble_sys_usage_valid(usage)) {
        return false;
    }
    pkt[0] = 0xFDU;
    pkt[1] = 0x0CU;
    pkt[2] = (uint8_t)(usage & 0xFFU);
    pkt[3] = (uint8_t)((usage >> 8U) & 0xFFU);
    pkt[4] = 0xFFU;
    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

bool ble_bridge_send_battery(uint8_t pct) {
    uint8_t pkt[5];

    pkt[0] = 0xFDU;
    pkt[1] = 0x0DU;
    pkt[2] = (pct > 100U) ? 100U : pct;
    pkt[3] = 0x00U;
    pkt[4] = 0xFFU;
    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

bool ble_bridge_send_cmd(uint8_t cmd) {
    uint8_t pkt[11];
    uint8_t i;

    if (cmd != 0x04U && cmd != 0x07U && cmd != 0x08U && cmd != 0x09U && cmd != 0x0AU && cmd != 0x11U) {
        return false;
    }
    pkt[0] = 0xFDU;
    pkt[1] = cmd;
    for (i = 2U; i < 10U; ++i) {
        pkt[i] = 0x01U;
    }
    pkt[10] = 0xFFU;
    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

bool ble_bridge_send_rf24_mode(void) {
    uint8_t pkt[11];
    uint8_t i;

    pkt[0] = 0xFDU;
    pkt[1] = BLE_BRIDGE_CMD_RF24_MODE;
    for (i = 2U; i < 10U; ++i) {
        pkt[i] = 0x00U;
    }
    pkt[10] = 0xFFU;
    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

bool ble_bridge_rf24_mode(const ble_bridge_state_t *st) {
    return (st != 0) && st->rf24_mode;
}

void ble_bridge_set_rf24_mode(ble_bridge_state_t *st, bool rf24) {
    if (st != 0) {
        st->rf24_mode = rf24;
    }
}

bool ble_bridge_send_query(void) {
    uint8_t pkt[5];

    pkt[0] = 0xFDU;
    pkt[1] = 0x10U;
    pkt[2] = 0x00U;
    pkt[3] = 0x00U;
    pkt[4] = 0xFFU;
    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

bool ble_bridge_request_name(ble_bridge_state_t *st, uint8_t op, const uint8_t name[BLE_BRIDGE_NAME_MAX]) {
    uint8_t pkt[BLE_BRIDGE_NAME_MAX + 4U];

    st->name_known = false;
    pkt[0] = 0xFDU;
    pkt[1] = 0x13U;
    pkt[2] = op;
    memcpy(&pkt[3], name, BLE_BRIDGE_NAME_MAX);
    pkt[BLE_BRIDGE_NAME_MAX + 3U] = 0xFFU;
    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

bool ble_bridge_request_radio(ble_bridge_state_t *st, uint8_t op) {
    const uint8_t pkt[5] = { 0xFDU, 0x14U, op, (uint8_t)(op ^ BLE_BRIDGE_RADIO_OP_KEY), 0xFFU };

    st->radio_info_known = false;
    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

bool ble_bridge_send_idle_mode(bool relaxed) {
    uint8_t mode = relaxed ? 1U : 0U;
    const uint8_t pkt[5] = { 0xFDU, BLE_BRIDGE_CMD_IDLE_MODE, mode, (uint8_t)(mode ^ BLE_BRIDGE_IDLE_KEY), 0xFFU };

    return send_frame(pkt, (uint16_t)sizeof(pkt));
}

void ble_bridge_set_muted(bool muted) {
    s_muted = muted;
}

void ble_bridge_rx_reset(ble_bridge_state_t *st) {
    st->rx_in_frame = false;
    st->rx_len = 0U;
}

void ble_bridge_flush_empty(void) {
    static const uint8_t zero_keys[6] = { 0 };

    uart_ble_flush_tx();
    (void)ble_bridge_send_keyboard(0U, zero_keys);
    (void)ble_bridge_send_consumer(0U);
    (void)ble_bridge_send_system(0U);
    uart_ble_flush_tx();
}

uint32_t ble_bridge_tx_frames(void) {
    return s_tx_frames;
}

void ble_bridge_reconnect_begin(ble_bridge_state_t *st, uint32_t now_ms, uint16_t wait_ms) {
    uint32_t w;

    if (st == 0) {
        return;
    }
    st->q_head = 0U;
    st->q_len = 0U;
    st->reconnecting = true;
    st->link_confirmed = false;
    st->start_ms = now_ms;
    st->last_replay_ms = 0UL;
    st->have_replay_ts = false;
    if (wait_ms == 0U) {
        st->wait_link_only = true;
        st->ready_ms = now_ms + BLE_RECONNECT_TIMEOUT_MS;
    } else {
        st->wait_link_only = false;
        w = (uint32_t)wait_ms;
        if (w > BLE_RECONNECT_TIMEOUT_MS) {
            w = BLE_RECONNECT_TIMEOUT_MS;
        }
        st->ready_ms = now_ms + w;
    }
    st->shadow_mods = 0U;
    memset(st->shadow_keys, 0, sizeof(st->shadow_keys));
    st->shadow_cons = 0U;
    st->shadow_sys = 0U;
    st->replay_mods = 0U;
    memset(st->replay_keys, 0, sizeof(st->replay_keys));
    st->replay_cons = 0U;
    st->replay_sys = 0U;
}

void ble_bridge_queue_push_report(
    ble_bridge_state_t *st,
    uint8_t mods,
    const uint8_t keys[6],
    uint16_t cons,
    uint16_t sys
) {
    uint8_t k[6];
    uint8_t i;

    if (st == 0) {
        return;
    }
    mods = sanitize_ble_mods(mods);
    for (i = 0U; i < 6U; ++i) {
        k[i] = sanitize_ble_key((keys != 0) ? keys[i] : 0U);
        if (k[i] != 0U && i > 0U && memchr(k, k[i], i) != 0) {
            k[i] = 0U;
        }
    }
    if (!ble_cons_usage_valid(cons)) {
        cons = 0U;
    }
    if (!ble_sys_usage_valid(sys)) {
        sys = 0U;
    }
    for (i = 0U; i < 6U; ++i) {
        if (st->shadow_keys[i] != 0U && !contains_key6(k, st->shadow_keys[i])) {
            push_ev(st, BLE_EV_KEY_UP, mods, (uint16_t)st->shadow_keys[i]);
        }
    }
    if (mods != st->shadow_mods) {
        push_ev(st, BLE_EV_MODS, mods, 0U);
    }
    for (i = 0U; i < 6U; ++i) {
        if (k[i] != 0U && !contains_key6(st->shadow_keys, k[i])) {
            push_ev(st, BLE_EV_KEY_DOWN, mods, (uint16_t)k[i]);
        }
    }
    if (cons != st->shadow_cons) {
        push_ev(st, BLE_EV_CONS, 0U, cons);
    }
    if (sys != st->shadow_sys) {
        push_ev(st, BLE_EV_SYS, 0U, sys);
    }
    st->shadow_mods = mods;
    memcpy(st->shadow_keys, k, 6U);
    st->shadow_cons = cons;
    st->shadow_sys = sys;
}

void ble_bridge_reconnect_cancel(ble_bridge_state_t *st) {
    if (st == 0) {
        return;
    }
    st->q_head = 0U;
    st->q_len = 0U;
    st->shadow_mods = 0U;
    memset(st->shadow_keys, 0, sizeof(st->shadow_keys));
    st->shadow_cons = 0U;
    st->shadow_sys = 0U;
    st->replay_mods = 0U;
    memset(st->replay_keys, 0, sizeof(st->replay_keys));
    st->replay_cons = 0U;
    st->replay_sys = 0U;
    st->last_replay_ms = 0UL;
    st->have_replay_ts = false;
    st->wait_link_only = false;
    st->reconnecting = false;
}

static void cancel_reconnect_on_timeout(ble_bridge_state_t *st) {
    ble_bridge_reconnect_cancel(st);
    ble_bridge_flush_empty();
    st->timeout_flushes++;
}

static bool converge_shadow_state(ble_bridge_state_t *st, uint32_t now_ms) {
    if (st->replay_mods != st->shadow_mods || memcmp(st->replay_keys, st->shadow_keys, 6U) != 0) {
        if (st->have_replay_ts && (now_ms - st->last_replay_ms) < BLE_RECONNECT_PACE_MS) {
            return false;
        }
        if (!ble_bridge_send_keyboard(st->shadow_mods, st->shadow_keys)) {
            return false;
        }
        st->replay_mods = st->shadow_mods;
        memcpy(st->replay_keys, st->shadow_keys, 6U);
        st->last_replay_ms = now_ms;
        st->have_replay_ts = true;
    }
    if (st->replay_cons != st->shadow_cons) {
        if (!ble_bridge_send_consumer(st->shadow_cons)) {
            return false;
        }
        st->replay_cons = st->shadow_cons;
    }
    if (st->replay_sys != st->shadow_sys) {
        if (!ble_bridge_send_system(st->shadow_sys)) {
            return false;
        }
        st->replay_sys = st->shadow_sys;
    }
    return true;
}

bool ble_bridge_queue_pump(ble_bridge_state_t *st, uint32_t now_ms, bool link_ready) {
    uint8_t dispatched = 0U;

    if (st == 0 || !st->reconnecting) {
        return false;
    }
    if (link_ready) {
        st->link_confirmed = true;
    }
    if (!st->link_confirmed) {
        if ((now_ms - st->start_ms) >= BLE_RECONNECT_TIMEOUT_MS) {
            if (st->q_head < st->q_len) {
                cancel_reconnect_on_timeout(st);
            } else {
                st->q_head = 0U;
                st->q_len = 0U;
                st->reconnecting = false;
            }
            return false;
        }
        if (st->wait_link_only || (int32_t)(now_ms - st->ready_ms) < 0) {
            return true;
        }
        st->link_confirmed = true;
    }
    while (st->q_head < st->q_len && dispatched < 4U) {
        ble_bridge_ev_t ev = st->q[st->q_head];
        bool is_kbd = (ev.type == BLE_EV_KEY_DOWN || ev.type == BLE_EV_KEY_UP || ev.type == BLE_EV_MODS);
        bool ok = true;

        if (is_kbd && st->have_replay_ts && (now_ms - st->last_replay_ms) < BLE_RECONNECT_PACE_MS) {
            break;
        }
        if (ev.type == BLE_EV_KEY_DOWN) {
            uint8_t next_keys[6];
            memcpy(next_keys, st->replay_keys, 6U);
            replay_add_key6(next_keys, (uint8_t)(ev.code & 0xFFU));
            ok = ble_bridge_send_keyboard(ev.mods, next_keys);
            if (ok) {
                st->replay_mods = ev.mods;
                memcpy(st->replay_keys, next_keys, 6U);
            }
        } else if (ev.type == BLE_EV_KEY_UP) {
            uint8_t next_keys[6];
            memcpy(next_keys, st->replay_keys, 6U);
            replay_del_key6(next_keys, (uint8_t)(ev.code & 0xFFU));
            ok = ble_bridge_send_keyboard(ev.mods, next_keys);
            if (ok) {
                st->replay_mods = ev.mods;
                memcpy(st->replay_keys, next_keys, 6U);
            }
        } else if (ev.type == BLE_EV_MODS) {
            ok = ble_bridge_send_keyboard(ev.mods, st->replay_keys);
            if (ok) {
                st->replay_mods = ev.mods;
            }
        } else if (ev.type == BLE_EV_CONS) {
            ok = ble_bridge_send_consumer(ev.code);
            if (ok) {
                st->replay_cons = ev.code;
            }
        } else if (ev.type == BLE_EV_SYS) {
            ok = ble_bridge_send_system(ev.code);
            if (ok) {
                st->replay_sys = ev.code;
            }
        }
        if (!ok) {
            break;
        }
        if (is_kbd) {
            st->last_replay_ms = now_ms;
            st->have_replay_ts = true;
        }
        st->q_head++;
        dispatched++;
    }
    if (st->q_head >= st->q_len) {
        if (!converge_shadow_state(st, now_ms)) {
            return true;
        }
        st->q_head = 0U;
        st->q_len = 0U;
        st->reconnecting = false;
        return false;
    }
    return true;
}

bool ble_bridge_is_reconnecting(const ble_bridge_state_t *st) {
    return (st != 0) && st->reconnecting;
}

uint8_t ble_bridge_queue_len(const ble_bridge_state_t *st) {
    if (st == 0 || st->q_len <= st->q_head) {
        return 0U;
    }
    return (uint8_t)(st->q_len - st->q_head);
}

static bool rx_flag_val_valid(uint8_t flag, uint8_t val) {
    if (flag == 1U) {
        return val <= 2U;
    }
    if (flag == 2U || flag == 3U) {
        return val <= 4U;
    }
    return false;
}

static uint8_t rx_frame_len(uint8_t flag) {
    if (flag == 4U) {
        return (uint8_t)BLE_BRIDGE_RX_FRAME_MAX;
    }
    return (flag == 5U) ? (uint8_t)(BLE_BRIDGE_RADIO_INFO_LEN + 3U) : 4U;
}

bool ble_bridge_poll_rx(ble_bridge_state_t *st, ble_rx_event_t *ev) {
    uint8_t b;
    bool got = false;
    ble_rx_event_t local_ev;

    memset(&local_ev, 0, sizeof(local_ev));
    if (st == 0) {
        if (ev != 0) {
            *ev = local_ev;
        }
        return false;
    }
    local_ev.caps_on = st->caps_on;
    local_ev.ble_channel = st->ble_channel;

    while (uart_ble_read_byte(&b)) {
        if (st->rx_in_frame) {
            if (b == 0xFDU) {
                st->rx_buf[0] = 0xFDU;
                st->rx_len = 1U;
                st->rx_resyncs++;
                continue;
            }
            st->rx_buf[st->rx_len] = b;
            st->rx_len++;
            if (st->rx_len == rx_frame_len(st->rx_buf[1])) {
                uint8_t end = st->rx_buf[st->rx_len - 1U];

                st->rx_in_frame = false;
                st->rx_len = 0U;
                if (end == 0xFFU && st->rx_buf[1] == 4U) {
                    memcpy(st->name, &st->rx_buf[2], BLE_BRIDGE_NAME_MAX);
                    st->name_known = true;
                    got = true;
                } else if (end == 0xFFU && st->rx_buf[1] == 5U) {
                    memcpy(st->radio_info, &st->rx_buf[2], BLE_BRIDGE_RADIO_INFO_LEN);
                    st->radio_info_known = true;
                    got = true;
                } else if (end == 0xFFU && rx_flag_val_valid(st->rx_buf[1], st->rx_buf[2])) {
                    apply_rx_flag(st, &local_ev, st->rx_buf[1], st->rx_buf[2]);
                    got = true;
                }
            }
        } else if (b == 0xFDU) {
            st->rx_buf[0] = 0xFDU;
            st->rx_len = 1U;
            st->rx_in_frame = true;
        }
    }

    if (ev != 0) {
        *ev = local_ev;
    }
    return got;
}

bool ble_bridge_caps_on(const ble_bridge_state_t *st) {
    return (st != 0) && st->caps_on;
}

void ble_bridge_request_query(ble_bridge_state_t *st) {
    if (st != 0) {
        st->query_pending = true;
    }
}

bool ble_bridge_query_pump(ble_bridge_state_t *st, uint32_t now_ms, bool ble_active) {
    if (st == 0 || !st->query_pending) {
        return false;
    }
    if (!ble_active) {
        st->query_pending = false;
        return false;
    }
    if (st->query_sent && (now_ms - st->query_last_ms) < BLE_QUERY_MIN_INTERVAL_MS) {
        return false;
    }
    if (!ble_bridge_send_query()) {
        return false;
    }
    st->query_pending = false;
    st->query_sent = true;
    st->query_last_ms = now_ms;
    return true;
}

#ifdef HOST_TEST
void ble_bridge_test_reset_stats(void) {
    s_tx_frames = 0UL;
}
#endif
