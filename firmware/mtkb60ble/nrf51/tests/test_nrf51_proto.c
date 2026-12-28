#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "board_nrf51.h"
#include "ble_hid.h"
#include "bond_store.h"
#include "policy.h"
#include "power_off.h"
#include "report_fifo.h"
#include "sd_mock.h"
#include "uart_proto.h"

#if defined(ENABLE_RF24) && ENABLE_RF24
#include "rf24_core.h"
#endif

static void test_uart_framing_and_resync(void) {
    uart_cmd_t cmd;
    uint8_t tx[64];
    uint16_t tx_n;
    const uart_parser_t *ps;

    uart_proto_test_reset();
    uart_proto_init();
    assert(uart_proto_test_is_hw_enabled());
    assert(uart_proto_is_idle());

    const uint8_t garbage_and_kbd[] = {
        0x12U, 0x34U, 0xFFU,
        0xFDU, 0x00U, 0x02U, 0x00U, 0x04U, 0x05U, 0x00U, 0x00U, 0x00U, 0x00U, 0xFFU
    };
    uart_proto_test_inject_rx(garbage_and_kbd, (uint16_t)sizeof(garbage_and_kbd));
    assert(uart_proto_pop_cmd(&cmd));
    assert(cmd.type == UART_MSG_KEYBOARD);
    assert(cmd.mods == 0x02U);
    assert(cmd.keys[0] == 0x04U && cmd.keys[1] == 0x05U);
    assert(!uart_proto_pop_cmd(&cmd));

    const uint8_t dfu_then_cons[] = {
        0xFDU, 0x0EU, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0xFFU,
        0xFDU, 0x0BU, 0xE9U, 0x00U, 0xFFU
    };
    uart_proto_test_inject_rx(dfu_then_cons, (uint16_t)sizeof(dfu_then_cons));
    assert(uart_proto_pop_cmd(&cmd));
    assert(cmd.type == UART_MSG_CONSUMER);
    assert(cmd.usage16 == 0x00E9U);
    ps = uart_proto_test_parser();
    assert(ps->dfu_rejected == 1UL);

    const uint8_t unk_then_sys_batt[] = {
        0xFDU, 0x55U, 0x01U, 0x02U, 0xFFU,
        0xFDU, 0x0CU, 0x82U, 0x00U, 0xFFU,
        0xFDU, 0x0DU, 0x99U, 0x00U, 0xFFU
    };
    uart_proto_test_inject_rx(unk_then_sys_batt, (uint16_t)sizeof(unk_then_sys_batt));
    assert(uart_proto_pop_cmd(&cmd));
    assert(cmd.type == UART_MSG_SYSTEM);
    assert(cmd.usage16 == 0x0082U);
    assert(uart_proto_pop_cmd(&cmd));
    assert(cmd.type == UART_MSG_BATTERY);
    assert(cmd.battery_pct == 100U);
    assert(ps->ignored_cmds == 1UL);

    const uint8_t resync_and_bad_end[] = {
        0xFDU, 0x00U, 0x01U,
        0xFDU, 0x10U, 0x00U, 0x00U, 0xFFU,
        0xFDU, 0x0DU, 0x50U, 0x00U, 0xAAU,
        0xFDU, 0x08U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0xFFU,
        0xFDU, 0x04U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0xFFU
    };
    uart_proto_test_inject_rx(resync_and_bad_end, (uint16_t)sizeof(resync_and_bad_end));
    assert(uart_proto_pop_cmd(&cmd));
    assert(cmd.type == UART_MSG_QUERY_MODE);
    assert(uart_proto_pop_cmd(&cmd));
    assert(cmd.type == UART_MSG_SET_CH && cmd.channel == 1U);
    assert(uart_proto_pop_cmd(&cmd));
    assert(cmd.type == UART_MSG_UNPAIR);
    assert(!uart_proto_pop_cmd(&cmd));
    assert(ps->resyncs == 1UL);
    assert(ps->bad_frames == 1UL);

    const uint8_t partial[] = { 0xFDU, 0x0BU, 0x01U };
    uart_proto_test_inject_rx(partial, (uint16_t)sizeof(partial));
    assert(!uart_proto_pop_cmd(&cmd));
    assert(!uart_proto_is_idle());
    const uint8_t finish[] = { 0x00U, 0xFFU };
    uart_proto_test_inject_rx(finish, (uint16_t)sizeof(finish));
    assert(uart_proto_pop_cmd(&cmd));
    assert(uart_proto_is_idle());

    power_off_test_reset();
    power_off_init();
    const uint8_t stale_partial[] = { 0xFDU, 0x00U, 0x01U };
    uart_proto_test_inject_rx(stale_partial, (uint16_t)sizeof(stale_partial));
    assert(!uart_proto_pop_cmd(&cmd));
    assert(!uart_proto_is_idle());
    power_off_test_advance_ticks(UART_PARSER_STALE_TICKS - 1UL);
    uart_proto_expire_stale(power_off_ticks());
    assert(!uart_proto_is_idle());
    power_off_test_advance_ticks(1UL);
    uart_proto_expire_stale(power_off_ticks());
    assert(uart_proto_is_idle());
    assert(ps->bad_frames == 2UL);

    assert(uart_proto_send_caps(true));
    assert(uart_proto_send_caps(false));
    assert(uart_proto_send_link_ready(2U));
    assert(uart_proto_send_mode(1U));
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    const uint8_t expected_tx[] = {
        0xFDU, 0x01U, 0x01U, 0xFFU,
        0xFDU, 0x01U, 0x02U, 0xFFU,
        0xFDU, 0x02U, 0x02U, 0xFFU,
        0xFDU, 0x03U, 0x01U, 0xFFU
    };
    assert(tx_n == (uint16_t)sizeof(expected_tx));
    assert(memcmp(tx, expected_tx, sizeof(expected_tx)) == 0);

    uart_proto_deinit();
    assert(!uart_proto_test_is_hw_enabled());
}

static void test_bond_store_and_addresses(void) {
    uint8_t a0[6], a1[6], a2[6];
    bond_slot_t slot;
    const bond_slot_t *got;
    uint8_t sys_data[4] = { 0x11U, 0x22U, 0x33U, 0x44U };
    uint8_t *flash;
    uint8_t cur_page;
    uint8_t i;

    bond_store_test_reset(true);
    bond_store_test_set_ficr_addr(0xAABBCCDDU, 0x12345678U);
    bond_store_init();
    assert(bond_store_get_active_ch() == 0U);
    assert(bond_store_seq() == 0UL);
    assert(!bond_store_is_busy());

    bond_store_get_channel_addr(0U, a0);
    bond_store_get_channel_addr(1U, a1);
    bond_store_get_channel_addr(2U, a2);
    assert((a0[5] & 0xC0U) == 0xC0U);
    assert((a1[5] & 0xC0U) == 0xC0U);
    assert((a2[5] & 0xC0U) == 0xC0U);
    assert(memcmp(a0, a1, 6U) != 0);
    assert(memcmp(a1, a2, 6U) != 0);
    assert(memcmp(a0, a2, 6U) != 0);

    for (i = 0U; i < BOND_SLOTS; ++i) {
        memset(&slot, 0, sizeof(slot));
        slot.valid = 1U;
        slot.addr_type = 1U;
        slot.peer_addr[0] = (uint8_t)(0xA0U + i);
        slot.ltk[0] = (uint8_t)(0x10U + i);
        slot.ediv = (uint16_t)(0x1230U + i);
        slot.rand[0] = (uint8_t)(0x50U + i);
        slot.key_size = 16U;
        bond_store_set_slot(i, &slot);
        bond_store_poll();
        assert(!bond_store_is_busy());
    }
    bond_store_set_active_ch(2U);
    bond_store_poll();
    bond_store_update_sys_attr(2U, sys_data, 4U);
    bond_store_poll();
    assert(bond_store_seq() == 5UL);
    for (i = 0U; i < NV_PAGE_COUNT; ++i) {
        assert(bond_store_test_erase_count(i) >= 1UL);
    }

    cur_page = bond_store_test_current_page();
    flash = bond_store_test_flash_ptr();
    flash[(uint32_t)cur_page * NV_PAGE_SIZE + 20U] ^= 0x55U;

    bond_store_test_reset(false);
    bond_store_init();
    assert(bond_store_seq() == 4UL);
    assert(bond_store_get_active_ch() == 2U);
    got = bond_store_get_slot(1U);
    assert(got != 0 && got->valid == 1U && got->ediv == 0x1231U);

    bond_store_clear_slot(1U);
    bond_store_poll();
    bond_store_test_reset(false);
    bond_store_init();
    assert(bond_store_get_slot(1U)->valid == 0U);
    assert(bond_store_get_slot(0U)->valid == 1U);
    assert(bond_store_get_slot(2U)->valid == 1U);

    bond_store_test_set_busy_count(2U);
    bond_store_set_active_ch(0U);
    bond_store_poll();
    assert(bond_store_is_busy());
    bond_store_poll();
    assert(bond_store_is_busy());
    bond_store_poll();
    assert(!bond_store_is_busy());
    assert(bond_store_get_active_ch() == 0U);

    for (i = 0U; i < 4U; ++i) {
        bond_store_test_set_fail_next_op(true);
        if (i == 0U) {
            bond_store_set_active_ch(1U);
        }
        bond_store_poll();
    }
    assert(!bond_store_is_busy());
}

static void test_power_off_debounce(void) {
    const power_off_state_t *st;

    uart_proto_test_reset();
    uart_proto_init();
    power_off_test_reset();
    power_off_init();
    power_off_set_led(true);
    assert(power_off_test_led_state());

    power_off_test_set_wk(true);
    assert(!power_off_should_sleep(true, false));

    power_off_test_set_wk(false);
    assert(!power_off_should_sleep(true, false));
    power_off_test_advance_ticks(10UL);
    assert(!power_off_should_sleep(true, false));

    power_off_test_set_wk(true);
    assert(!power_off_should_sleep(true, false));
    st = power_off_test_state();
    assert(st->sleep_aborts == 1UL);
    assert(st->sleep_attempts == 0UL);

    power_off_test_set_wk(false);
    assert(!power_off_should_sleep(true, false));
    power_off_test_advance_ticks(POWER_OFF_DEBOUNCE_TICKS);
    assert(!power_off_should_sleep(false, false));
    assert(!power_off_should_sleep(true, true));
    assert(power_off_should_sleep(true, false));

    power_off_test_set_wk(true);
    assert(!power_off_commit_system_off());
    assert(power_off_test_system_off_calls() == 0UL);

    power_off_test_set_wk(false);
    assert(!power_off_should_sleep(true, false));
    power_off_test_advance_ticks(POWER_OFF_DEBOUNCE_TICKS);
    assert(power_off_should_sleep(true, false));
    assert(power_off_commit_system_off());
    assert(power_off_test_system_off_calls() == 1UL);
    assert(!power_off_test_led_state());
    assert(!uart_proto_test_is_hw_enabled());

    power_off_test_reset();
    power_off_init();
    power_off_test_advance_ticks(0x00FFFFF0UL);
    power_off_test_set_wk(false);
    assert(!power_off_should_sleep(true, false));
    power_off_test_advance_ticks(POWER_OFF_DEBOUNCE_TICKS - 1UL);
    assert(!power_off_should_sleep(true, false));
    power_off_test_advance_ticks(1UL);
    assert(power_off_ticks() == 0x000005UL);
    assert(power_off_should_sleep(true, false));
}

static void test_policy_helpers(void) {
    assert(policy_ticks_since(2UL, 0xFFFFFEUL) == 4UL);
    assert(policy_ticks_until(0xFFFFFEUL, 2UL) == 4UL);
    assert(policy_deadline_reached(5UL, 3UL));
    assert(!policy_deadline_reached(3UL, 5UL));
    assert(policy_deadline_reached(2UL, 0xFFFFFFUL));
    assert(!policy_deadline_reached(0xFFFFFEUL, 2UL));

    assert(policy_adv_restart_needed(false, false, true));
    assert(!policy_adv_restart_needed(true, false, true));
    assert(!policy_adv_restart_needed(false, true, true));
    assert(!policy_adv_restart_needed(false, false, false));

    assert(policy_pairing_allowed(false, false));
    assert(!policy_pairing_allowed(true, false));
    assert(policy_pairing_allowed(true, true));

    assert(policy_link_timeout_ticks(true) == 10UL * 1024UL);
    assert(policy_link_timeout_ticks(false) == 30UL * 1024UL);

    assert(!policy_uart_idle_due(POLICY_UART_IDLE_TICKS - 1UL, 0UL));
    assert(policy_uart_idle_due(POLICY_UART_IDLE_TICKS, 0UL));
    assert(!policy_uart_idle_due(0x000005UL, 0xFFFFF0UL));
    assert(policy_uart_idle_due(0x000006UL, 0xFFFFF0UL));
    assert(POLICY_UART_IDLE_TICKS == 22UL);
    assert(POLICY_UART_WAKE_IDLE_MS == 10UL);
    assert(policy_uart_margin_ok(POLICY_UART_IDLE_TICKS, POLICY_UART_WAKE_IDLE_MS));
    assert(POLICY_PPCP_SLAVE_LATENCY == 20U);
    assert(policy_conn_params_valid(POLICY_PPCP_MIN_CONN_INT, POLICY_PPCP_MAX_CONN_INT, POLICY_PPCP_SLAVE_LATENCY, POLICY_PPCP_CONN_SUP_TIMEOUT));
    assert(!policy_conn_params_valid(POLICY_PPCP_MIN_CONN_INT, POLICY_PPCP_MAX_CONN_INT, POLICY_PPCP_SLAVE_LATENCY, 63U));
    assert(policy_conn_params_valid(POLICY_PPCP_MIN_CONN_INT, POLICY_PPCP_MAX_CONN_INT, POLICY_PPCP_SLAVE_LATENCY, 64U));
    assert(!policy_conn_params_valid(12U, 6U, 0U, 400U));
    assert(!policy_conn_params_valid(6U, 12U, 500U, 400U));
    assert(!policy_uart_margin_ok(POLICY_UART_IDLE_TICKS - 1UL, POLICY_UART_WAKE_IDLE_MS));
    assert(!policy_uart_margin_ok(POLICY_UART_IDLE_TICKS, POLICY_UART_WAKE_IDLE_MS + 1UL));
    assert(!policy_uart_margin_ok(50UL, 40UL));
}

static void test_wake_scheduler_earliest_deadline(void) {
    uint32_t at = 0UL;

    power_off_test_reset();
    power_off_init();
    assert(!power_off_test_wake_armed_at(&at));
    power_off_schedule_wake(50UL);
    assert(power_off_test_wake_armed_at(&at) && at == 50UL);
    power_off_schedule_wake(400UL);
    assert(power_off_test_wake_armed_at(&at) && at == 50UL);
    power_off_schedule_wake(21UL);
    assert(power_off_test_wake_armed_at(&at) && at == 21UL);
    power_off_schedule_wake(1UL);
    assert(power_off_test_wake_armed_at(&at) && at == 2UL);
    power_off_test_fire_wake();
    assert(!power_off_test_wake_armed_at(&at));
    power_off_schedule_wake(400UL);
    assert(power_off_test_wake_armed_at(&at) && at == 400UL);

    power_off_test_reset();
    power_off_test_advance_ticks(0xFFFFF0UL);
    power_off_schedule_wake(0x20UL);
    assert(power_off_test_wake_armed_at(&at) && at == 0x000010UL);
    power_off_schedule_wake(0x40UL);
    assert(power_off_test_wake_armed_at(&at) && at == 0x000010UL);
    power_off_test_reset();
}

static void test_report_fifo_order_and_overflow(void) {
    report_fifo_t f;
    uint8_t rep[REPORT_FIFO_REPORT_LEN];
    uint8_t i;

    report_fifo_clear(&f);
    assert(report_fifo_len(&f) == 0U);
    assert(!report_fifo_front(&f, rep));
    for (i = 0U; i < REPORT_FIFO_CAP; ++i) {
        uint8_t in[REPORT_FIFO_REPORT_LEN] = { i, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
        assert(report_fifo_push(&f, in, 0UL));
    }
    assert(report_fifo_len(&f) == REPORT_FIFO_CAP);
    {
        uint8_t over[REPORT_FIFO_REPORT_LEN] = { 0xEEU, 0U, 0U, 0U, 0U, 0U, 0U, 0U };
        assert(!report_fifo_push(&f, over, 0UL));
    }
    assert(report_fifo_len(&f) == REPORT_FIFO_CAP);
    for (i = 0U; i < REPORT_FIFO_CAP - 1U; ++i) {
        assert(report_fifo_front(&f, rep));
        assert(rep[0] == i);
        report_fifo_pop(&f);
    }
    assert(report_fifo_front(&f, rep));
    assert(rep[0] == 0xEEU);
    report_fifo_pop(&f);
    assert(report_fifo_len(&f) == 0U);

    for (i = 0U; i < 10U; ++i) {
        uint8_t in[REPORT_FIFO_REPORT_LEN] = { (uint8_t)(0x40U + i), 0U, 0U, 0U, 0U, 0U, 0U, 0U };
        assert(report_fifo_push(&f, in, 0UL));
    }
    for (i = 0U; i < 10U; ++i) {
        assert(report_fifo_front(&f, rep) && rep[0] == (uint8_t)(0x40U + i));
        report_fifo_pop(&f);
    }
    for (i = 0U; i < REPORT_FIFO_CAP; ++i) {
        uint8_t in[REPORT_FIFO_REPORT_LEN] = { (uint8_t)(0x70U + i), 0U, 0U, 0U, 0U, 0U, 0U, 0U };
        assert(report_fifo_push(&f, in, 0UL));
    }
    assert(report_fifo_front(&f, rep) && rep[0] == 0x70U);
    report_fifo_clear(&f);
    assert(report_fifo_len(&f) == 0U);
}

static void test_uart_idle_suspend_and_wake(void) {
    uart_cmd_t cmd;
    uint8_t tx[16];
    uint8_t partial[] = { 0xFDU, 0x00U, 0x01U };
    uint32_t at = 0UL;

    power_off_test_reset();
    power_off_init();
    uart_proto_test_reset();
    uart_proto_init();
    assert(!uart_proto_is_suspended());

    uart_proto_service_idle(0UL);
    assert(power_off_test_wake_armed_at(&at) && at == POLICY_UART_IDLE_TICKS);
    power_off_test_advance_ticks(POLICY_UART_IDLE_TICKS - 1UL);
    uart_proto_service_idle(power_off_ticks());
    assert(!uart_proto_is_suspended());
    power_off_test_advance_ticks(1UL);
    uart_proto_service_idle(power_off_ticks());
    assert(uart_proto_is_suspended());
    assert(uart_proto_is_idle());

    uart_proto_test_set_rx_line(true);
    uart_proto_on_rx_sense();
    assert(!uart_proto_is_suspended());
    uart_proto_test_set_rx_line(false);

    uart_proto_service_idle(power_off_ticks());
    assert(!uart_proto_is_suspended());
    power_off_test_advance_ticks(POLICY_UART_IDLE_TICKS);
    uart_proto_service_idle(power_off_ticks());
    assert(uart_proto_is_suspended());
    assert(uart_proto_send_caps(true));
    assert(!uart_proto_is_suspended());
    assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 4U);

    power_off_test_advance_ticks(POLICY_UART_IDLE_TICKS);
    uart_proto_test_set_rx_line(true);
    uart_proto_service_idle(power_off_ticks());
    assert(!uart_proto_is_suspended());
    uart_proto_test_set_rx_line(false);

    power_off_test_advance_ticks(POLICY_UART_IDLE_TICKS);
    uart_proto_service_idle(power_off_ticks());
    assert(uart_proto_is_suspended());
    uart_proto_test_set_rx_line(false);
    uart_proto_on_rx_sense();
    assert(!uart_proto_is_suspended());

    assert(UART_PARSER_STALE_TICKS > POLICY_UART_IDLE_TICKS);
    uart_proto_test_inject_rx(partial, (uint16_t)sizeof(partial));
    assert(!uart_proto_pop_cmd(&cmd));
    assert(!uart_proto_is_idle());
    power_off_test_advance_ticks(POLICY_UART_IDLE_TICKS);
    uart_proto_service_idle(power_off_ticks());
    assert(!uart_proto_is_suspended());
    power_off_test_advance_ticks(UART_PARSER_STALE_TICKS - POLICY_UART_IDLE_TICKS);
    uart_proto_expire_stale(power_off_ticks());
    assert(uart_proto_is_idle());
    uart_proto_service_idle(power_off_ticks());
    assert(uart_proto_is_suspended());

    uart_proto_test_inject_overrun();
    assert(uart_proto_overrun_count() == 1UL);
    uart_proto_deinit();
    assert(!uart_proto_is_suspended());
    power_off_test_reset();
}

static void test_bond_store_sync_error_budget(void) {
    uint32_t polls = 0UL;

    bond_store_test_reset(true);
    bond_store_init();
    bond_store_test_set_sync_fail(true);
    bond_store_set_active_ch(1U);
    while (bond_store_is_busy() && polls < 16UL) {
        bond_store_poll();
        polls++;
    }
    assert(!bond_store_is_busy());
    assert(polls <= 6UL);

    bond_store_test_set_sync_fail(false);
    bond_store_set_active_ch(2U);
    polls = 0UL;
    while (bond_store_is_busy() && polls < 16UL) {
        bond_store_poll();
        polls++;
    }
    assert(!bond_store_is_busy());
    assert(bond_store_get_active_ch() == 2U);

    bond_store_test_set_sync_fail(true);
    bond_store_set_active_ch(0U);
    polls = 0UL;
    while (bond_store_is_busy() && polls < 16UL) {
        bond_store_poll();
        polls++;
    }
    assert(!bond_store_is_busy());
    bond_store_test_set_sync_fail(false);
}

static void test_pair_window_regressions(void) {
    static const uint8_t exp_salt0_ch0[6] = { 0x78U, 0x69U, 0x1EU, 0xB4U, 0xE0U, 0xD3U };
    uint8_t a[6];
    uint8_t b[6];
    uint8_t c[6];
    uint8_t all[BOND_SLOTS][6];
    bond_slot_t slot;
    const bond_slot_t *got;
    uart_cmd_t cmd;
    const uart_parser_t *ps;
    uint32_t now;
    uint32_t deadline;
    uint32_t before;
    uint8_t ch;
    uint8_t i;
    uint8_t j;

    assert(policy_pair_window_salt(0x00U) == 1U);
    assert(policy_pair_window_salt(0x7FU) == 0x80U);
    assert(policy_pair_window_salt(0xFEU) == 0xFFU);
    assert(policy_pair_window_salt(0xFFU) == 1U);

    now = (POLICY_TICK_MASK - 100UL) & POLICY_TICK_MASK;
    deadline = (now + POLICY_PAIR_WINDOW_TICKS) & POLICY_TICK_MASK;
    assert(policy_pair_window_open(true, now, deadline));
    assert(policy_pair_window_open(true, (now + POLICY_PAIR_WINDOW_TICKS - 1UL) & POLICY_TICK_MASK, deadline));
    assert(!policy_pair_window_open(true, deadline, deadline));
    assert(!policy_pair_window_open(true, (deadline + 5UL) & POLICY_TICK_MASK, deadline));
    assert(!policy_pair_window_open(false, now, deadline));
    assert(POLICY_PAIR_WINDOW_TICKS == 60UL * POLICY_TICK_HZ);

    assert(policy_pairing_window_allowed(true, true, false));
    assert(policy_pairing_window_allowed(true, false, false));
    assert(!policy_pairing_window_allowed(false, true, false));
    assert(policy_pairing_window_allowed(false, false, false));
    assert(policy_pairing_window_allowed(false, true, true));

    bond_store_test_reset(true);
    bond_store_test_set_ficr_addr(0x11223344UL, 0x55667788UL);
    bond_store_get_channel_addr(0U, a);
    assert(memcmp(a, exp_salt0_ch0, 6U) == 0);
    bond_store_get_channel_addr_salted(0U, 0U, b);
    assert(memcmp(a, b, 6U) == 0);
    bond_store_get_channel_addr_salted(0U, 1U, c);
    assert(memcmp(a, c, 6U) != 0);
    assert((c[5] & 0xC0U) == 0xC0U);
    assert(c[3] == (uint8_t)(a[3] ^ 1U));
    assert(memcmp(a, c, 3U) == 0 && a[4] == c[4] && a[5] == c[5]);

    for (ch = 0U; ch < BOND_SLOTS; ++ch) {
        bond_store_get_channel_addr_salted(ch, 0U, all[ch]);
    }
    for (i = 0U; i < BOND_SLOTS; ++i) {
        for (j = (uint8_t)(i + 1U); j < BOND_SLOTS; ++j) {
            assert(memcmp(all[i], all[j], 6U) != 0);
        }
    }

    memset(&slot, 0, sizeof(slot));
    slot.valid = 1U;
    slot.addr_type = 1U;
    slot.peer_addr[0] = 0xAAU;
    bond_store_set_slot(0U, &slot);
    got = bond_store_get_slot(0U);
    assert(bond_store_get_salt(0U) == 0U);
    bond_store_get_channel_addr(0U, a);
    assert(memcmp(a, exp_salt0_ch0, 6U) == 0);

    got = bond_store_get_slot(0U);
    assert(got->valid == 1U && got->reserved[0] == 0U && got->peer_addr[0] == 0xAAU);

    memset(&slot, 0, sizeof(slot));
    slot.valid = 1U;
    slot.addr_type = 1U;
    slot.peer_addr[0] = 0xBBU;
    slot.reserved[0] = policy_pair_window_salt(bond_store_get_salt(0U));
    bond_store_set_slot(0U, &slot);
    got = bond_store_get_slot(0U);
    assert(got->reserved[0] == 1U && got->peer_addr[0] == 0xBBU);
    bond_store_get_channel_addr(0U, b);
    bond_store_get_channel_addr_salted(0U, 1U, c);
    assert(memcmp(b, c, 6U) == 0);

    uart_proto_test_reset();
    uart_proto_init();
    {
        const uint8_t pair_frame[] = { 0xFDU, 0x11U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0xFFU };
        const uint8_t dfu_frame[] = { 0xFDU, 0x0EU, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0xFFU };

        uart_proto_test_inject_rx(pair_frame, (uint16_t)sizeof(pair_frame));
        assert(uart_proto_pop_cmd(&cmd));
        assert(cmd.type == UART_MSG_PAIR);
        ps = uart_proto_test_parser();
        before = ps->dfu_rejected;
        uart_proto_test_inject_rx(dfu_frame, (uint16_t)sizeof(dfu_frame));
        assert(!uart_proto_pop_cmd(&cmd));
        assert(ps->dfu_rejected == before + 1UL);
    }
}

typedef struct {
    bool ok;
    uint8_t n;
    uint8_t kind[96];
    uint8_t len[96];
    uint8_t data[96][8];
} aud147_tx_t;

static bool aud147_send(void *ctx, uint8_t kind, const uint8_t *data, uint8_t len) {
    aud147_tx_t *tx = (aud147_tx_t *)ctx;

    if (!tx->ok) {
        return false;
    }
    tx->kind[tx->n] = kind;
    tx->len[tx->n] = len;
    memcpy(tx->data[tx->n], data, len);
    tx->n++;
    return true;
}

static void aud147_rep(uint8_t out[REPORT_FIFO_REPORT_LEN], uint8_t mods, uint8_t key) {
    memset(out, 0, REPORT_FIFO_REPORT_LEN);
    out[0] = mods;
    out[2] = key;
}

static void test_aud147_held_reports(void) {
    report_hold_t h;
    aud147_tx_t tx;
    uint8_t p[REPORT_FIFO_REPORT_LEN];
    uint8_t r[REPORT_FIFO_REPORT_LEN];
    uint8_t cons[REPORT_HOLD_CONS_LEN] = { 0xE9U, 0x00U };
    uint32_t at = 0UL;
    uint8_t i;

    aud147_rep(p, 0x02U, 0x04U);
    aud147_rep(r, 0x00U, 0x00U);

    memset(&h, 0, sizeof(h));
    memset(&tx, 0, sizeof(tx));
    tx.ok = true;
    report_hold_clear(&h);

    assert(report_fifo_push(&h.kbd, p, 1000UL));
    assert(report_fifo_push(&h.kbd, r, 1100UL));
    report_hold_flush(&h, 1200UL, false, true, aud147_send, &tx);
    assert(tx.n == 0U && report_hold_pending(&h));
    report_hold_flush(&h, 1300UL, true, true, aud147_send, &tx);
    assert(tx.n == 2U && tx.kind[0] == REPORT_HOLD_KIND_KBD && tx.len[0] == REPORT_FIFO_REPORT_LEN);
    assert(memcmp(tx.data[0], p, REPORT_FIFO_REPORT_LEN) == 0 && memcmp(tx.data[1], r, REPORT_FIFO_REPORT_LEN) == 0);
    assert(!report_hold_pending(&h));

    report_hold_clear(&h);
    memset(&tx, 0, sizeof(tx));
    tx.ok = true;
    assert(report_fifo_push(&h.kbd, p, 0UL));
    assert(report_fifo_push(&h.kbd, r, 1000UL));
    report_hold_flush(&h, POLICY_REPORT_HOLD_TICKS - 1UL, false, true, aud147_send, &tx);
    assert(report_hold_pending(&h) && report_fifo_len(&h.kbd) == 2U);
    report_hold_flush(&h, POLICY_REPORT_HOLD_TICKS, true, true, aud147_send, &tx);
    assert(tx.n == 1U && memcmp(tx.data[0], r, REPORT_FIFO_REPORT_LEN) == 0);

    report_hold_clear(&h);
    memset(&tx, 0, sizeof(tx));
    tx.ok = true;
    assert(report_fifo_push(&h.kbd, p, 0UL));
    assert(report_fifo_push(&h.kbd, r, 3500UL));
    report_hold_flush(&h, 3600UL, true, true, aud147_send, &tx);
    assert(tx.n == 1U && memcmp(tx.data[0], r, REPORT_FIFO_REPORT_LEN) == 0);
    assert(!report_hold_pending(&h));

    report_hold_clear(&h);
    memset(&tx, 0, sizeof(tx));
    tx.ok = true;
    aud147_rep(p, 0x00U, 0x00U);
    for (i = 0U; i < REPORT_FIFO_CAP + 4U; i++) {
        uint8_t s[REPORT_FIFO_REPORT_LEN];
        aud147_rep(s, (i % 2U) ? 0x00U : 0x02U, (uint8_t)(0x04U + i));
        (void)report_fifo_push(&h.kbd, s, 2000UL + i);
        memcpy(p, s, REPORT_FIFO_REPORT_LEN);
    }
    assert(report_fifo_len(&h.kbd) == REPORT_FIFO_CAP);
    report_hold_flush(&h, 2100UL, true, true, aud147_send, &tx);
    assert(tx.n == REPORT_FIFO_CAP && memcmp(tx.data[REPORT_FIFO_CAP - 1U], p, REPORT_FIFO_REPORT_LEN) == 0);
    assert(!report_hold_pending(&h));

    report_hold_clear(&h);
    memset(&tx, 0, sizeof(tx));
    tx.ok = true;
    assert(REPORT_FIFO_CAP == 64U);
    for (i = 0U; i < 24U; i++) {
        uint8_t pr[REPORT_FIFO_REPORT_LEN];
        uint8_t rl[REPORT_FIFO_REPORT_LEN];

        aud147_rep(pr, 0x00U, (uint8_t)(0x04U + i));
        aud147_rep(rl, 0x00U, 0x00U);
        assert(report_fifo_push(&h.kbd, pr, 120UL * i));
        assert(report_fifo_push(&h.kbd, rl, 120UL * i + 60UL));
    }
    report_hold_flush(&h, 2950UL, false, true, aud147_send, &tx);
    assert(tx.n == 0U && report_fifo_len(&h.kbd) == 48U);
    report_hold_flush(&h, 2950UL, true, true, aud147_send, &tx);
    assert(tx.n == 48U && !report_hold_pending(&h));
    for (i = 0U; i < 24U; i++) {
        assert(tx.data[2U * i][2] == (uint8_t)(0x04U + i) && tx.data[2U * i + 1U][2] == 0x00U);
    }

    report_hold_clear(&h);
    memset(&tx, 0, sizeof(tx));
    tx.ok = false;
    assert(report_fifo_push(&h.kbd, p, 0UL));
    report_hold_flush(&h, 1UL, true, true, aud147_send, &tx);
    assert(tx.n == 0U && report_hold_pending(&h));
    tx.ok = true;
    report_hold_flush(&h, 2UL, true, true, aud147_send, &tx);
    assert(tx.n == 1U && !report_hold_pending(&h));

    report_hold_clear(&h);
    memset(&tx, 0, sizeof(tx));
    tx.ok = true;
    assert(report_fifo_push(&h.kbd, p, 0UL));
    report_hold_set_slot(&h.cons, cons, 0UL);
    report_hold_set_slot(&h.sys, cons, 0UL);
    report_hold_clear(&h);
    assert(!report_hold_pending(&h));
    report_hold_flush(&h, 1UL, true, true, aud147_send, &tx);
    assert(tx.n == 0U);

    assert(policy_report_hold_allowed(true, false, false));
    assert(!policy_report_hold_allowed(true, true, false));
    assert(!policy_report_hold_allowed(true, false, true));
    assert(!policy_report_hold_allowed(false, false, false));

    assert(!policy_report_send_ready(true, false, true, true, false));
    assert(!policy_report_send_ready(true, true, false, true, false));
    assert(!policy_report_send_ready(true, true, true, false, false));
    assert(!policy_report_send_ready(true, true, true, true, true));
    assert(!policy_report_send_ready(false, true, true, true, false));
    assert(policy_report_send_ready(true, true, true, true, false));

    report_hold_clear(&h);
    memset(&tx, 0, sizeof(tx));
    tx.ok = true;
    assert(report_fifo_push(&h.kbd, p, 0UL));
    report_hold_flush(&h, 10UL, false, true, aud147_send, &tx);
    assert(tx.n == 0U && report_hold_pending(&h));
    report_hold_flush(&h, 10UL, false, false, aud147_send, &tx);
    assert(tx.n == 0U && !report_hold_pending(&h));

    report_hold_clear(&h);
    memset(&tx, 0, sizeof(tx));
    tx.ok = true;
    assert(report_fifo_push(&h.kbd, p, 0xFFFFF0UL));
    assert(report_fifo_push(&h.kbd, r, 0xFFFFF8UL));
    assert(!policy_report_expired(0x000BEFUL, 0xFFFFF0UL));
    assert(policy_report_expired(0x000BF0UL, 0xFFFFF0UL));
    report_hold_flush(&h, 0x000BF0UL, true, true, aud147_send, &tx);
    assert(tx.n == 1U && memcmp(tx.data[0], r, REPORT_FIFO_REPORT_LEN) == 0);

    report_hold_clear(&h);
    memset(&tx, 0, sizeof(tx));
    tx.ok = true;
    report_hold_set_slot(&h.cons, cons, 50UL);
    assert(report_hold_oldest(&h, 200UL, &at) && at == 50UL);
    assert(report_fifo_push(&h.kbd, p, 100UL));
    assert(report_hold_oldest(&h, 200UL, &at) && at == 50UL);
    report_hold_flush(&h, 50UL + POLICY_REPORT_HOLD_TICKS - 1UL, false, true, aud147_send, &tx);
    assert(report_hold_pending(&h) && h.cons.on);
    report_hold_flush(&h, 50UL + POLICY_REPORT_HOLD_TICKS, false, true, aud147_send, &tx);
    assert(!h.cons.on && report_hold_pending(&h));
    report_hold_set_slot(&h.sys, cons, 1000UL);
    report_hold_flush(&h, 1100UL, true, true, aud147_send, &tx);
    assert(tx.n == 2U && tx.kind[0] == REPORT_HOLD_KIND_KBD && tx.kind[1] == REPORT_HOLD_KIND_SYS);
    assert(!report_hold_pending(&h));
    assert(!report_hold_oldest(&h, 1100UL, &at));
}

static void test_rf24_uart_gate(void) {
    uart_cmd_t cmd;
    uint8_t tx[16];
    uint16_t n;
    const uart_parser_t *ps;
    const uint8_t rf_unify[] = {
        0xFDU, UART_CMD_RF_24G, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xFFU
    };
    const uint8_t rf_legacy[] = {
        0xFDU, UART_CMD_RF_24G, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xFFU
    };
    const uint8_t dfu_frame[] = {
        0xFDU, UART_CMD_FORBIDDEN_DFU, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0xFFU
    };

    uart_proto_test_reset();
    uart_proto_init();

    uart_proto_test_inject_rx(dfu_frame, (uint16_t)sizeof(dfu_frame));
    assert(!uart_proto_pop_cmd(&cmd));
    ps = uart_proto_test_parser();
    assert(ps->dfu_rejected == 1UL);

    uart_proto_test_inject_rx(rf_unify, (uint16_t)sizeof(rf_unify));
    uart_proto_test_inject_rx(rf_legacy, (uint16_t)sizeof(rf_legacy));
#if defined(ENABLE_RF24) && ENABLE_RF24
    assert(uart_proto_pop_cmd(&cmd));
    assert(cmd.type == UART_MSG_RF_24G);
    assert(cmd.channel == 0U);
    assert(uart_proto_pop_cmd(&cmd));
    assert(cmd.type == UART_MSG_RF_24G);
    assert(cmd.channel == 0U);
    assert(uart_proto_send_mode(UART_MODE_RF24));
    n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 4U && tx[0] == 0xFDU && tx[1] == UART_TX_FLAG_MODE && tx[2] == UART_MODE_RF24 && tx[3] == 0xFFU);
#else
    assert(!uart_proto_pop_cmd(&cmd));
    assert(ps->ignored_cmds == 2UL);
    assert(uart_proto_send_mode(UART_MODE_RF24));
    n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 4U && tx[0] == 0xFDU && tx[1] == UART_TX_FLAG_MODE && tx[2] == 0U && tx[3] == 0xFFU);
#endif
}

#if defined(ENABLE_RF24) && ENABLE_RF24
typedef struct {
    uint8_t ch;
    uint8_t addr[RF24_ADDR_LEN];
    rf24_nv_state_t nv;
    bool has_nv;
    uint32_t now;
    uint32_t tx_count;
    uint8_t last_tx[RF24_ESB_MAX_PAYLOAD];
    uint8_t last_tx_len;
} proto_rf24_mock_t;

static rf24_err_t pr_set_ch(void *ctx, uint8_t ch) {
    ((proto_rf24_mock_t *)ctx)->ch = ch;
    return RF24_OK;
}

static rf24_err_t pr_set_addr(void *ctx, const uint8_t addr[RF24_ADDR_LEN]) {
    memcpy(((proto_rf24_mock_t *)ctx)->addr, addr, RF24_ADDR_LEN);
    return RF24_OK;
}

static rf24_err_t pr_set_cfg(void *ctx, const rf24_radio_cfg_t *cfg) {
    (void)ctx;
    (void)cfg;
    return RF24_OK;
}

static rf24_err_t pr_tx(void *ctx,
                        const uint8_t *tx,
                        uint8_t tx_len,
                        uint8_t pid,
                        uint8_t max_tries,
                        uint8_t *ack_rx,
                        uint8_t ack_max,
                        uint8_t *ack_len) {
    (void)max_tries;
    proto_rf24_mock_t *m = (proto_rf24_mock_t *)ctx;
    (void)pid;
    (void)ack_rx;
    (void)ack_max;
    m->tx_count++;
    if (tx_len <= sizeof(m->last_tx)) {
        memcpy(m->last_tx, tx, tx_len);
        m->last_tx_len = tx_len;
    }
    *ack_len = 0U;
    return RF24_OK;
}

#if !RF24_RECEIVER_OLD
static const uint8_t s_sbox[256] = {
    0x63U, 0x7cU, 0x77U, 0x7bU, 0xf2U, 0x6bU, 0x6fU, 0xc5U,
    0x30U, 0x01U, 0x67U, 0x2bU, 0xfeU, 0xd7U, 0xabU, 0x76U,
    0xcaU, 0x82U, 0xc9U, 0x7dU, 0xfaU, 0x59U, 0x47U, 0xf0U,
    0xadU, 0xd4U, 0xa2U, 0xafU, 0x9cU, 0xa4U, 0x72U, 0xc0U,
    0xb7U, 0xfdU, 0x93U, 0x26U, 0x36U, 0x3fU, 0xf7U, 0xccU,
    0x34U, 0xa5U, 0xe5U, 0xf1U, 0x71U, 0xd8U, 0x31U, 0x15U,
    0x04U, 0xc7U, 0x23U, 0xc3U, 0x18U, 0x96U, 0x05U, 0x9aU,
    0x07U, 0x12U, 0x80U, 0xe2U, 0xebU, 0x27U, 0xb2U, 0x75U,
    0x09U, 0x83U, 0x2cU, 0x1aU, 0x1bU, 0x6eU, 0x5aU, 0xa0U,
    0x52U, 0x3bU, 0xd6U, 0xb3U, 0x29U, 0xe3U, 0x2fU, 0x84U,
    0x53U, 0xd1U, 0x00U, 0xedU, 0x20U, 0xfcU, 0xb1U, 0x5bU,
    0x6aU, 0xcbU, 0xbeU, 0x39U, 0x4aU, 0x4cU, 0x58U, 0xcfU,
    0xd0U, 0xefU, 0xaaU, 0xfbU, 0x43U, 0x4dU, 0x33U, 0x85U,
    0x45U, 0xf9U, 0x02U, 0x7fU, 0x50U, 0x3cU, 0x9fU, 0xa8U,
    0x51U, 0xa3U, 0x40U, 0x8fU, 0x92U, 0x9dU, 0x38U, 0xf5U,
    0xbcU, 0xb6U, 0xdaU, 0x21U, 0x10U, 0xffU, 0xf3U, 0xd2U,
    0xcdU, 0x0cU, 0x13U, 0xecU, 0x5fU, 0x97U, 0x44U, 0x17U,
    0xc4U, 0xa7U, 0x7eU, 0x3dU, 0x64U, 0x5dU, 0x19U, 0x73U,
    0x60U, 0x81U, 0x4fU, 0xdcU, 0x22U, 0x2aU, 0x90U, 0x88U,
    0x46U, 0xeeU, 0xb8U, 0x14U, 0xdeU, 0x5eU, 0x0bU, 0xdbU,
    0xe0U, 0x32U, 0x3aU, 0x0aU, 0x49U, 0x06U, 0x24U, 0x5cU,
    0xc2U, 0xd3U, 0xacU, 0x62U, 0x91U, 0x95U, 0xe4U, 0x79U,
    0xe7U, 0xc8U, 0x37U, 0x6dU, 0x8dU, 0xd5U, 0x4eU, 0xa9U,
    0x6cU, 0x56U, 0xf4U, 0xeaU, 0x65U, 0x7aU, 0xaeU, 0x08U,
    0xbaU, 0x78U, 0x25U, 0x2eU, 0x1cU, 0xa6U, 0xb4U, 0xc6U,
    0xe8U, 0xddU, 0x74U, 0x1fU, 0x4bU, 0xbdU, 0x8bU, 0x8aU,
    0x70U, 0x3eU, 0xb5U, 0x66U, 0x48U, 0x03U, 0xf6U, 0x0eU,
    0x61U, 0x35U, 0x57U, 0xb9U, 0x86U, 0xc1U, 0x1dU, 0x9eU,
    0xe1U, 0xf8U, 0x98U, 0x11U, 0x69U, 0xd9U, 0x8eU, 0x94U,
    0x9bU, 0x1eU, 0x87U, 0xe9U, 0xceU, 0x55U, 0x28U, 0xdfU,
    0x8cU, 0xa1U, 0x89U, 0x0dU, 0xbfU, 0xe6U, 0x42U, 0x68U,
    0x41U, 0x99U, 0x2dU, 0x0fU, 0xb0U, 0x54U, 0xbbU, 0x16U
};

static uint8_t gf_mul2(uint8_t x) {
    return (uint8_t)((x << 1U) ^ (((x >> 7U) & 1U) * 0x1BU));
}

static void aes128_ecb_ref(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    static const uint8_t rcon[10] = {
        0x01U, 0x02U, 0x04U, 0x08U, 0x10U, 0x20U, 0x40U, 0x80U, 0x1BU, 0x36U
    };
    uint8_t rk[176];
    uint8_t st[16];
    uint8_t round;
    uint8_t i;

    memcpy(rk, key, 16U);
    for (round = 0U; round < 10U; round++) {
        uint8_t *prev = &rk[round * 16U];
        uint8_t *cur = &rk[(round + 1U) * 16U];
        cur[0] = (uint8_t)(prev[0] ^ s_sbox[prev[13]] ^ rcon[round]);
        cur[1] = (uint8_t)(prev[1] ^ s_sbox[prev[14]]);
        cur[2] = (uint8_t)(prev[2] ^ s_sbox[prev[15]]);
        cur[3] = (uint8_t)(prev[3] ^ s_sbox[prev[12]]);
        for (i = 4U; i < 16U; i++) {
            cur[i] = (uint8_t)(prev[i] ^ cur[i - 4U]);
        }
    }

    for (i = 0U; i < 16U; i++) {
        st[i] = (uint8_t)(in[i] ^ rk[i]);
    }

    for (round = 1U; round <= 10U; round++) {
        uint8_t tmp[16];
        for (i = 0U; i < 16U; i++) {
            st[i] = s_sbox[st[i]];
        }
        tmp[0] = st[0];
        tmp[1] = st[5];
        tmp[2] = st[10];
        tmp[3] = st[15];
        tmp[4] = st[4];
        tmp[5] = st[9];
        tmp[6] = st[14];
        tmp[7] = st[3];
        tmp[8] = st[8];
        tmp[9] = st[13];
        tmp[10] = st[2];
        tmp[11] = st[7];
        tmp[12] = st[12];
        tmp[13] = st[1];
        tmp[14] = st[6];
        tmp[15] = st[11];

        if (round < 10U) {
            for (i = 0U; i < 16U; i += 4U) {
                uint8_t a = tmp[i];
                uint8_t b = tmp[i + 1U];
                uint8_t c = tmp[i + 2U];
                uint8_t d = tmp[i + 3U];
                uint8_t t = (uint8_t)(a ^ b ^ c ^ d);
                st[i] = (uint8_t)(a ^ t ^ gf_mul2((uint8_t)(a ^ b)));
                st[i + 1U] = (uint8_t)(b ^ t ^ gf_mul2((uint8_t)(b ^ c)));
                st[i + 2U] = (uint8_t)(c ^ t ^ gf_mul2((uint8_t)(c ^ d)));
                st[i + 3U] = (uint8_t)(d ^ t ^ gf_mul2((uint8_t)(d ^ a)));
            }
        } else {
            memcpy(st, tmp, 16U);
        }

        for (i = 0U; i < 16U; i++) {
            st[i] ^= rk[round * 16U + i];
        }
    }

    memcpy(out, st, 16U);
}

static rf24_err_t pr_aes(void *ctx,
                         const uint8_t key[RF24_KEY_LEN],
                         const uint8_t in[RF24_KEY_LEN],
                         uint8_t out[RF24_KEY_LEN]) {
    (void)ctx;
    aes128_ecb_ref(key, in, out);
    return RF24_OK;
}

static rf24_err_t pr_rng(void *ctx, uint8_t *out, size_t len) {
    size_t i;
    (void)ctx;
    for (i = 0U; i < len; i++) {
        out[i] = (uint8_t)(0x31U + i);
    }
    return RF24_OK;
}
#endif

static uint32_t pr_now(void *ctx) {
    return ((proto_rf24_mock_t *)ctx)->now;
}

static rf24_err_t pr_load(void *ctx, rf24_nv_state_t *out) {
    proto_rf24_mock_t *m = (proto_rf24_mock_t *)ctx;
    if (!m->has_nv) {
        memset(out, 0xFF, sizeof(*out));
        return RF24_OK;
    }
    *out = m->nv;
    return RF24_OK;
}

static rf24_err_t pr_save(void *ctx, const rf24_nv_state_t *in) {
    proto_rf24_mock_t *m = (proto_rf24_mock_t *)ctx;
    m->nv = *in;
    m->has_nv = true;
    return RF24_OK;
}

static void test_rf24_integration_and_runner(void) {
    proto_rf24_mock_t m;
    rf24_hal_t hal = { 0 };
    rf24_core_t core;
    rf24_runner_t runner;
    uart_parser_t p;
    uart_cmd_t cmd;
    rf24_kbd_report_t rep = { .mods = 0x02U, .reserved = 0U, .keys = { 0x04U, 0U, 0U, 0U, 0U, 0U } };
    const uint8_t frame_24g[11] = {
        0xFDU, UART_CMD_RF_24G, 0x7FU, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0xFFU
    };
    uint8_t tx_buf[16];
    uint16_t tx_n;
    size_t i;
    uint32_t wait_ms = 0UL;

    uart_proto_test_reset();
    uart_proto_init();
    assert(uart_proto_send_mode(UART_MODE_RF24));
    tx_n = uart_proto_test_take_tx(tx_buf, sizeof(tx_buf));
    assert(tx_n == 4U && tx_buf[0] == 0xFDU && tx_buf[1] == 0x03U &&
           tx_buf[2] == 0x03U && tx_buf[3] == 0xFFU);

    uart_proto_parser_init(&p);
    for (i = 0U; i < 10U; i++) {
        assert(!uart_proto_parser_feed(&p, frame_24g[i], &cmd));
    }
    assert(uart_proto_parser_feed(&p, frame_24g[10], &cmd));
    assert(cmd.type == UART_MSG_RF_24G);
    assert(cmd.channel == 0U);

    assert(rf24_boot_mode_encode(false) == 0x00U);
    assert(!rf24_boot_mode_decode(0x00U));
    assert(!rf24_boot_mode_decode(0xA5U));
    assert(rf24_boot_mode_decode(rf24_boot_mode_encode(true)));
    assert(!rf24_boot_should_enter(true, RF24_GPREGRET_MAGIC_VAL, true));
    assert(rf24_boot_should_enter(false, RF24_GPREGRET_MAGIC_VAL, false));
    assert(rf24_boot_should_enter(false, 0x00U, true));
    assert(!rf24_boot_should_enter(false, 0x00U, false));

    memset(&m, 0, sizeof(m));
    hal.ctx = &m;
    hal.set_channel = pr_set_ch;
    hal.set_tx_addr = pr_set_addr;
    hal.set_radio_cfg = pr_set_cfg;
    hal.tx_packet = pr_tx;
    hal.now_ms = pr_now;
    hal.store_load = pr_load;
    hal.store_save = pr_save;
    hal.log_event = NULL;

#if RF24_RECEIVER_OLD
    hal.aes128_ecb_encrypt = NULL;
    hal.random_bytes = NULL;
    assert(rf24_core_init(&core, &hal, NULL) == RF24_OK);
    assert(rf24_core_get_rx_type(&core) == RF24_RX_LEGACY);
    rf24_runner_init(&runner, &core, 0UL);
    assert(rf24_runner_on_enter(&runner, 0UL, true) == RF24_OK);
    assert(rf24_runner_prepare_pair(&runner) == RF24_ERR_UNSUPPORTED);
    assert(rf24_runner_enqueue_keyboard(&runner, &rep, 10UL) == RF24_OK);
    assert(rf24_runner_poll(&runner, 10UL) == RF24_OK);
    assert(m.tx_count == 1UL && m.last_tx_len == 8U && m.last_tx[0] == 0x02U && m.last_tx[2] == 0x04U);

    rf24_runner_on_sleep(&runner);
    assert(m.tx_count == 2UL && m.last_tx[0] == 0x00U && m.last_tx[2] == 0x00U);
    assert(!rf24_runner_next_wake_ms(&runner, 20UL, &wait_ms));
    assert(rf24_runner_on_wake(&runner, 30UL) == RF24_OK);
    rf24_runner_on_exit(&runner);
    assert(m.tx_count == 2UL && m.last_tx[0] == 0x00U && m.last_tx[2] == 0x00U);
    assert(rf24_runner_unpair(&runner) == RF24_ERR_UNSUPPORTED);
#else
    {
        const uint8_t wpid[2] = { 0x40U, 0x2DU };
        const uint8_t serial[4] = { 0x11U, 0x22U, 0x33U, 0x44U };
        unifying_pair_cfg_t cfg;

        hal.aes128_ecb_encrypt = pr_aes;
        hal.random_bytes = pr_rng;
        rf24_init_kbd_pair_cfg(&cfg,
                               wpid,
                               serial,
                               (const uint8_t *)"MTKB60BLE",
                               9U,
                               90U,
                               (RF24_UNIFYING_PROTOCOL_CONFIRMED != 0));
        assert(cfg.caps == 0x0DU);
        assert(cfg.nonzero_tag == 0x1AU);
        assert(cfg.report_types[0] == 0x1EU && cfg.report_types[1] == 0x40U &&
               cfg.report_types[2] == 0x00U && cfg.report_types[3] == 0x00U);
        assert(cfg.usability == 0x04U);

        assert(rf24_core_init(&core, &hal, &cfg) == RF24_OK);
        assert(rf24_core_get_rx_type(&core) == RF24_RX_LOGITECH_UNIFYING);
        assert(rf24_core_set_saved_mode(&core, true) == RF24_OK);
        assert(rf24_core_saved_mode(&core));
        rf24_runner_init(&runner, &core, 40UL);
        assert(rf24_runner_on_enter(&runner, 40UL, false) == RF24_OK);
        assert(!rf24_core_is_pairing(&core));
        assert(rf24_runner_on_enter(&runner, 45UL, true) == RF24_OK);
        if (RF24_UNIFYING_PROTOCOL_CONFIRMED != 0) {
            assert(rf24_core_is_pairing(&core));
            assert(rf24_core_cancel_pairing(&core) == RF24_OK);
            assert(!rf24_core_is_pairing(&core));
            assert(rf24_core_start_pairing(&core) == RF24_OK);
            assert(rf24_core_is_pairing(&core));
            rf24_runner_on_sleep(&runner);
            assert(!rf24_core_is_pairing(&core));
            assert(!rf24_runner_next_wake_ms(&runner, 50UL, &wait_ms));
            assert(rf24_runner_on_wake(&runner, 60UL) == RF24_OK);
            assert(!rf24_core_is_pairing(&core));
        } else {
            (void)rep;
            assert(!rf24_core_is_pairing(&core));
        }
        rf24_runner_on_exit(&runner);
        assert(rf24_runner_unpair(&runner) == RF24_OK);
    }
#endif
}
#endif

static void test_mtkb60ble_ble_hid_board_integration(void) {
    uart_cmd_t cmd;
    uint8_t tx[64];
    uint16_t tx_n;

    assert(PIN_WK == 0U && PIN_LED == 1U && PIN_UART_TX == 9U && PIN_UART_RX == 11U);
    assert(BOARD_NRF_LED == 1 && BOARD_WK_PULSE == 0);
    assert(BOARD_NAME_LEN == 9U);

    sd_mock_reset();
#if defined(ENABLE_RF24) && ENABLE_RF24
    rf24_mock_reset();
#endif
    uart_proto_test_reset();
    bond_store_test_reset(true);
    power_off_test_reset();
    uart_proto_init();
    bond_store_init();
    power_off_init();
    ble_hid_init();

    assert(g_sd_mock.dev_name_len == 11U);
    assert(memcmp(g_sd_mock.dev_name, "MTKB60BLE-1", 11U) == 0);
    assert(power_off_test_led_state());
    power_off_test_advance_ticks(100UL);
    (void)ble_hid_tick_led();
    assert(!power_off_test_led_state());

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 2U;
    ble_hid_handle_cmd(&cmd);
    assert(bond_store_get_active_ch() == 2U);
    assert(memcmp(g_sd_mock.dev_name, "MTKB60BLE-3", 11U) == 0);
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 4U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == 0x02U && tx[3] == 0xFFU);
#if defined(ENABLE_RF24) && ENABLE_RF24
    cmd.type = UART_MSG_RF_24G;
    ble_hid_handle_cmd(&cmd);
    assert(ble_hid_is_rf24_active());
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == UART_MODE_RF24 && tx[3] == 0xFFU);
    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 0U;
    ble_hid_handle_cmd(&cmd);
    assert(!ble_hid_is_rf24_active());
    assert(bond_store_get_active_ch() == 0U);
    assert(memcmp(g_sd_mock.dev_name, "MTKB60BLE-1", 11U) == 0);
#endif
}

int main(void) {
    test_uart_framing_and_resync();
    test_bond_store_and_addresses();
    test_power_off_debounce();
    test_policy_helpers();
    test_wake_scheduler_earliest_deadline();
    test_report_fifo_order_and_overflow();
    test_aud147_held_reports();
    test_uart_idle_suspend_and_wake();
    test_bond_store_sync_error_budget();
    test_pair_window_regressions();
    test_rf24_uart_gate();
#if defined(ENABLE_RF24) && ENABLE_RF24
    test_rf24_integration_and_runner();
#endif
    test_mtkb60ble_ble_hid_board_integration();
    printf("test_nrf51_proto: ALL PASS\n");
    return 0;
}
