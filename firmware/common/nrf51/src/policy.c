#include "policy.h"

uint32_t policy_ticks_since(uint32_t now, uint32_t then) {
    return (now - then) & POLICY_TICK_MASK;
}

uint32_t policy_ticks_until(uint32_t now, uint32_t deadline) {
    return (deadline - now) & POLICY_TICK_MASK;
}

bool policy_deadline_reached(uint32_t now, uint32_t deadline) {
    return policy_ticks_since(now, deadline) < POLICY_TICK_HALF;
}

bool policy_adv_restart_needed(bool connected, bool sleeping, bool adv_off) {
    return !connected && !sleeping && adv_off;
}

bool policy_pairing_allowed(bool slot_valid, bool encrypted_with_bond) {
    return !slot_valid || encrypted_with_bond;
}

uint32_t policy_link_timeout_ticks(bool slot_valid) {
    return slot_valid ? POLICY_LINK_TIMEOUT_VALID_TICKS : POLICY_LINK_TIMEOUT_EMPTY_TICKS;
}

uint8_t policy_pair_window_salt(uint8_t slot_salt) {
    return (slot_salt == 0xFFU) ? 1U : (uint8_t)(slot_salt + 1U);
}

bool policy_pair_window_open(bool armed, uint32_t now, uint32_t deadline) {
    return armed && !policy_deadline_reached(now, deadline);
}

bool policy_pairing_window_allowed(bool window_open, bool slot_valid, bool encrypted_with_bond) {
    return window_open || policy_pairing_allowed(slot_valid, encrypted_with_bond);
}

bool policy_uart_idle_due(uint32_t now, uint32_t last_activity) {
    return policy_ticks_since(now, last_activity) >= POLICY_UART_IDLE_TICKS;
}

bool policy_uart_margin_ok(uint32_t tail_ticks, uint32_t wake_idle_ms) {
    return (tail_ticks - 1UL) * 1000UL >= (wake_idle_ms + POLICY_UART_WAKE_MARGIN_MS) * POLICY_TICK_HZ;
}

bool policy_report_expired(uint32_t now, uint32_t at) {
    return policy_ticks_since(now, at) >= POLICY_REPORT_HOLD_TICKS;
}

bool policy_report_hold_allowed(bool slot_valid, bool window_open, bool sleeping) {
    return slot_valid && !window_open && !sleeping;
}

bool policy_report_send_ready(bool connected, bool encrypted, bool bonded, bool cccd, bool link_drop) {
    return connected && encrypted && bonded && cccd && !link_drop;
}

bool policy_conn_params_valid(uint16_t min_int, uint16_t max_int, uint16_t latency, uint16_t timeout) {
    return min_int >= 6U && min_int <= max_int && max_int <= 3200U && latency <= 499U
        && timeout >= 10U && timeout <= 3200U
        && (uint32_t)timeout * 4UL > ((uint32_t)latency + 1UL) * (uint32_t)max_int;
}

bool wake_sched_request(wake_sched_t *s, uint32_t now, uint32_t ticks_ahead, uint32_t *arm_at) {
    uint32_t d = (ticks_ahead < POLICY_WAKE_MIN_TICKS) ? POLICY_WAKE_MIN_TICKS : ticks_ahead;
    uint32_t at = (now + d) & POLICY_TICK_MASK;

    if (s == 0 || arm_at == 0) {
        return false;
    }
    if (s->armed && policy_ticks_until(now, s->at) <= policy_ticks_until(now, at)) {
        return false;
    }
    s->armed = true;
    s->at = at;
    *arm_at = at;
    return true;
}

void wake_sched_fired(wake_sched_t *s) {
    if (s != 0) {
        s->armed = false;
    }
}

void wake_sched_cancel(wake_sched_t *s) {
    if (s != 0) {
        s->armed = false;
    }
}
