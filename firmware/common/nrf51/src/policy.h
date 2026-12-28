#ifndef POLICY_H
#define POLICY_H

#include <stdbool.h>
#include <stdint.h>

#define POLICY_TICK_MASK 0x00FFFFFFUL
#define POLICY_TICK_HALF 0x00800000UL
#define POLICY_TICK_HZ 1024UL
#define POLICY_LINK_TIMEOUT_VALID_TICKS (10UL * POLICY_TICK_HZ)
#define POLICY_LINK_TIMEOUT_EMPTY_TICKS (30UL * POLICY_TICK_HZ)
#define POLICY_ADV_RETRY_TICKS POLICY_TICK_HZ
#define POLICY_UART_IDLE_TICKS 22UL
#define POLICY_UART_WAKE_IDLE_MS 10UL
#define POLICY_UART_WAKE_MARGIN_MS 10UL
#define POLICY_WAKE_MIN_TICKS 2UL
#define POLICY_PAIR_WINDOW_TICKS (60UL * POLICY_TICK_HZ)
#define POLICY_REPORT_HOLD_TICKS (3000UL * POLICY_TICK_HZ / 1000UL)
#define POLICY_PPCP_MIN_CONN_INT 6U
#define POLICY_PPCP_MAX_CONN_INT 12U
#define POLICY_PPCP_SLAVE_LATENCY 20U
#define POLICY_PPCP_CONN_SUP_TIMEOUT 400U
#ifndef POLICY_PPCP_RELAXED_MIN_CONN_INT
#define POLICY_PPCP_RELAXED_MIN_CONN_INT 24U
#endif
#ifndef POLICY_PPCP_RELAXED_MAX_CONN_INT
#define POLICY_PPCP_RELAXED_MAX_CONN_INT 48U
#endif
#ifndef POLICY_PPCP_RELAXED_SLAVE_LATENCY
#define POLICY_PPCP_RELAXED_SLAVE_LATENCY 30U
#endif
#ifndef POLICY_PPCP_RELAXED_CONN_SUP_TIMEOUT
#define POLICY_PPCP_RELAXED_CONN_SUP_TIMEOUT 600U
#endif

typedef struct {
    bool armed;
    uint32_t at;
} wake_sched_t;

uint32_t policy_ticks_since(uint32_t now, uint32_t then);
uint32_t policy_ticks_until(uint32_t now, uint32_t deadline);
bool policy_deadline_reached(uint32_t now, uint32_t deadline);
bool policy_adv_restart_needed(bool connected, bool sleeping, bool adv_off);
bool policy_pairing_allowed(bool slot_valid, bool encrypted_with_bond);
uint32_t policy_link_timeout_ticks(bool slot_valid);
uint8_t policy_pair_window_salt(uint8_t slot_salt);
bool policy_pair_window_open(bool armed, uint32_t now, uint32_t deadline);
bool policy_pairing_window_allowed(bool window_open, bool slot_valid, bool encrypted_with_bond);
bool policy_uart_idle_due(uint32_t now, uint32_t last_activity);
bool policy_uart_margin_ok(uint32_t tail_ticks, uint32_t wake_idle_ms);
bool policy_report_expired(uint32_t now, uint32_t at);
bool policy_report_hold_allowed(bool slot_valid, bool window_open, bool sleeping);
bool policy_report_send_ready(bool connected, bool encrypted, bool bonded, bool cccd, bool link_drop);
bool policy_conn_params_valid(uint16_t min_int, uint16_t max_int, uint16_t latency, uint16_t timeout);

bool wake_sched_request(wake_sched_t *s, uint32_t now, uint32_t ticks_ahead, uint32_t *arm_at);
void wake_sched_fired(wake_sched_t *s);
void wake_sched_cancel(wake_sched_t *s);

#endif
