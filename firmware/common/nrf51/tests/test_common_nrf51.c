#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "ble_hid.h"
#include "board_nrf51.h"
#include "bond_store.h"
#include "policy.h"
#include "power_off.h"
#include "radio_update.h"
#include "report_fifo.h"
#include "sd_mock.h"
#include "uart_proto.h"

#if defined(ENABLE_RF24) && ENABLE_RF24
#include "rf24_core.h"
#endif

static void reset_all(bool wipe_flash) {
    sd_mock_reset();
#if defined(ENABLE_RF24) && ENABLE_RF24
    rf24_mock_reset();
#endif
    uart_proto_test_reset();
    bond_store_test_reset(wipe_flash);
    power_off_test_reset();
    uart_proto_init();
    bond_store_init();
    power_off_init();
    ble_hid_init();
}

static void push_gap_connected(uint16_t handle) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_GAP_EVT_CONNECTED;
    ev.evt.gap_evt.conn_handle = handle;
    sd_mock_push_ble_evt(&ev);
}

static void push_gap_disconnected(uint16_t handle) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_GAP_EVT_DISCONNECTED;
    ev.evt.gap_evt.conn_handle = handle;
    sd_mock_push_ble_evt(&ev);
}

static void push_gap_timeout_adv(void) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_GAP_EVT_TIMEOUT;
    ev.evt.gap_evt.params.timeout.src = BLE_GAP_TIMEOUT_SRC_ADVERTISING;
    sd_mock_push_ble_evt(&ev);
}

static void push_gap_sec_params_req(uint16_t handle) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_GAP_EVT_SEC_PARAMS_REQUEST;
    ev.evt.gap_evt.conn_handle = handle;
    ev.evt.gap_evt.params.sec_params_request.peer_params.kdist_peer.id = 1U;
    sd_mock_push_ble_evt(&ev);
}

static void push_gap_sec_info_req(uint16_t handle, uint16_t ediv, const uint8_t rand8[8]) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_GAP_EVT_SEC_INFO_REQUEST;
    ev.evt.gap_evt.conn_handle = handle;
    ev.evt.gap_evt.params.sec_info_request.enc_info = 1U;
    ev.evt.gap_evt.params.sec_info_request.master_id.ediv = ediv;
    memcpy(ev.evt.gap_evt.params.sec_info_request.master_id.rand, rand8, 8U);
    sd_mock_push_ble_evt(&ev);
}

static void push_gap_auth_status(uint16_t handle, uint8_t status, bool bonded) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_GAP_EVT_AUTH_STATUS;
    ev.evt.gap_evt.conn_handle = handle;
    ev.evt.gap_evt.params.auth_status.auth_status = status;
    ev.evt.gap_evt.params.auth_status.bonded = bonded ? 1U : 0U;
    sd_mock_push_ble_evt(&ev);
}

static void push_gap_conn_sec_update(uint16_t handle, uint8_t sm, uint8_t lv) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_GAP_EVT_CONN_SEC_UPDATE;
    ev.evt.gap_evt.conn_handle = handle;
    ev.evt.gap_evt.params.conn_sec_update.conn_sec.sec_mode.sm = sm;
    ev.evt.gap_evt.params.conn_sec_update.conn_sec.sec_mode.lv = lv;
    sd_mock_push_ble_evt(&ev);
}

static void push_gatts_write(uint16_t handle, const uint8_t *data, uint16_t len) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_GATTS_EVT_WRITE;
    ev.evt.gatts_evt.params.write.handle = handle;
    ev.evt.gatts_evt.params.write.len = len;
    if (data != 0 && len > 0U && len <= 16U) {
        memcpy(ev.evt.gatts_evt.params.write.data, data, len);
    }
    sd_mock_push_ble_evt(&ev);
}

static void push_gatts_sys_attr_missing(uint16_t handle) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_GATTS_EVT_SYS_ATTR_MISSING;
    ev.evt.gatts_evt.conn_handle = handle;
    sd_mock_push_ble_evt(&ev);
}

static void push_tx_complete(void) {
    ble_evt_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.header.evt_id = BLE_EVT_TX_COMPLETE;
    sd_mock_push_ble_evt(&ev);
}

static void test_ble_hid_init_adv_and_led(void) {
    uart_cmd_t cmd;
    uint32_t wake;

    reset_all(true);
    assert(ble_hid_is_sd_enabled());
    assert(!ble_hid_is_connected());
    assert(!ble_hid_is_rf24_active());
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);
    assert(g_sd_mock.h_kbd_in_val != 0U && g_sd_mock.h_kbd_in_cccd != 0U);
    assert(g_sd_mock.report_map_len > 20U);

    wake = ble_hid_tick_led();
    assert(wake <= 100UL);
    power_off_test_advance_ticks(100UL);
    wake = ble_hid_tick_led();
    assert(wake == 400UL);
#if BOARD_NRF_LED
    assert(!power_off_test_led_state());
#endif

    push_gap_timeout_adv();
    ble_hid_poll_events();
    assert(g_sd_mock.adv_running && !g_sd_mock.adv_fast);

    push_gap_timeout_adv();
    ble_hid_poll_events();
    assert(!g_sd_mock.adv_running);

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_KEYBOARD;
    cmd.keys[0] = 0x04U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);
}

static void test_ble_hid_pairing_security_and_reports(void) {
    static const uint8_t ltk[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    static const uint8_t rand8[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    static const uint8_t peer_addr[6] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01 };
    static const uint8_t irk[16] = { 0xA5 };
    uint8_t tx[64];
    uint16_t tx_n;
    uart_cmd_t cmd;
    uint8_t b;

    reset_all(true);
    sd_mock_populate_peer_keys(ltk, 0x1234U, rand8, peer_addr, irk);

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_PAIR;
    ble_hid_handle_cmd(&cmd);

    push_gap_connected(1U);
    ble_hid_poll_events();
    assert(ble_hid_is_connected());

    push_gap_sec_params_req(1U);
    ble_hid_poll_events();
    assert(g_sd_mock.sec_params_reply_calls == 1UL);
    assert(g_sd_mock.last_sec_status == BLE_GAP_SEC_STATUS_SUCCESS);

    sd_mock_set_cccd(g_sd_mock.h_kbd_in_cccd, 0x0001U);
    push_gap_auth_status(1U, BLE_GAP_SEC_STATUS_SUCCESS, true);
    ble_hid_poll_events();
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 0U);

    push_gap_conn_sec_update(1U, 1U, 2U);
    ble_hid_poll_events();
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[0] == 0xFDU && tx[1] == 0x02U && tx[2] == 0x00U && tx[3] == 0xFFU);
    assert(tx[4] == 0xFDU && tx[5] == 0x01U && tx[6] == 0x02U && tx[7] == 0xFFU);

    b = 0x02U;
    push_gatts_write(g_sd_mock.h_kbd_out_val, &b, 1U);
    ble_hid_poll_events();
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 4U && tx[0] == 0xFDU && tx[1] == 0x01U && tx[2] == 0x01U && tx[3] == 0xFFU);

    g_sd_mock.hvx_err = BLE_ERROR_NO_TX_PACKETS;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_KEYBOARD;
    cmd.mods = 0x02U;
    cmd.keys[0] = 0x04U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.hvx_log_cnt == 0U);

    g_sd_mock.hvx_err = NRF_SUCCESS;
    push_tx_complete();
    ble_hid_poll_events();
    assert(g_sd_mock.hvx_log_cnt == 1U && g_sd_mock.hvx_log[0].handle == g_sd_mock.h_kbd_in_val);
    assert(g_sd_mock.hvx_log[0].data[0] == 0x02U && g_sd_mock.hvx_log[0].data[2] == 0x04U);

    b = 0x00U;
    push_gatts_write(g_sd_mock.h_proto_mode_val, &b, 1U);
    ble_hid_poll_events();
    cmd.keys[0] = 0x05U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.hvx_log_cnt == 2U && g_sd_mock.hvx_log[1].handle == g_sd_mock.h_boot_in_val);

    cmd.type = UART_MSG_CONSUMER;
    cmd.usage16 = 0x00E9U;
    ble_hid_handle_cmd(&cmd);
    cmd.type = UART_MSG_SYSTEM;
    cmd.usage16 = 0x0082U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.hvx_log_cnt == 4U);

    sd_mock_set_cccd(g_sd_mock.h_batt_cccd, 0x0001U);
    cmd.type = UART_MSG_BATTERY;
    cmd.battery_pct = 85U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.hvx_log_cnt == 5U && g_sd_mock.hvx_log[4].handle == g_sd_mock.h_batt_val);

    push_gap_disconnected(1U);
    ble_hid_poll_events();
    assert(!ble_hid_is_connected());

    push_gap_connected(2U);
    ble_hid_poll_events();
    push_gap_sec_params_req(2U);
    ble_hid_poll_events();
    assert(g_sd_mock.last_sec_status == BLE_GAP_SEC_STATUS_PAIRING_NOT_SUPP);

    push_gap_sec_info_req(2U, 0x1234U, rand8);
    ble_hid_poll_events();
    assert(g_sd_mock.sec_info_reply_had_enc);
    assert(g_sd_mock.last_sec_info_enc.ltk_len == 16U && memcmp(g_sd_mock.last_sec_info_enc.ltk, ltk, 16U) == 0);
    push_gap_conn_sec_update(2U, 1U, 2U);
    ble_hid_poll_events();
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[0] == 0xFDU && tx[1] == 0x02U && tx[2] == 0x00U);

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_QUERY_MODE;
    ble_hid_handle_cmd(&cmd);
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == 0x00U);

    ble_hid_prepare_sleep();
    assert(g_sd_mock.disconnect_calls >= 1UL);
    ble_hid_resume_from_abort();
    assert(g_sd_mock.adv_running);

    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 1U;
    ble_hid_handle_cmd(&cmd);
    assert(bond_store_get_active_ch() == 1U);

    cmd.type = UART_MSG_UNPAIR;
    ble_hid_handle_cmd(&cmd);
    assert(bond_store_get_slot(1U)->valid == 0U);
}

static const sd_mock_char_record_t *find_char_by_handle(uint16_t val_handle) {
    uint16_t i;
    for (i = 0U; i < g_sd_mock.char_cnt; ++i) {
        if (g_sd_mock.chars[i].val_handle == val_handle) {
            return &g_sd_mock.chars[i];
        }
    }
    return 0;
}

static const sd_mock_char_record_t *find_char_by_uuid(uint16_t uuid) {
    uint16_t i;
    for (i = 0U; i < g_sd_mock.char_cnt; ++i) {
        if (g_sd_mock.chars[i].uuid == uuid) {
            return &g_sd_mock.chars[i];
        }
    }
    return 0;
}

static void assert_char_spec(
    const sd_mock_char_record_t *c,
    uint8_t r,
    uint8_t wwr,
    uint8_t w,
    uint8_t n,
    uint8_t r_sm,
    uint8_t r_lv,
    uint8_t w_sm,
    uint8_t w_lv,
    bool has_cccd,
    uint8_t cw_sm,
    uint8_t cw_lv,
    uint16_t max_len
) {
    assert(c != 0);
    assert(c->props_read == r && c->props_write_wo_resp == wwr && c->props_write == w && c->props_notify == n);
    assert(c->read_sm == r_sm && c->read_lv == r_lv);
    assert(c->write_sm == w_sm && c->write_lv == w_lv);
    assert(c->has_cccd == has_cccd);
    if (has_cccd) {
        assert(c->cccd_read_sm == 1U && c->cccd_read_lv == 1U);
        assert(c->cccd_write_sm == cw_sm && c->cccd_write_lv == cw_lv);
    }
    assert(c->max_len == max_len);
}

static void test_ble_hid_gatt_characteristics_and_sd_err(void) {
    uint16_t h_dis;
    uint16_t h_bas;
    uint16_t h_hids;

    reset_all(true);
    assert(g_sd_mock.ble_enable_params.gatts_enable_params.service_changed == 0U);
    assert(g_sd_mock.ppcp_set_calls == 1UL);
    assert(g_sd_mock.ppcp.min_conn_interval == POLICY_PPCP_MIN_CONN_INT);
    assert(g_sd_mock.ppcp.max_conn_interval == POLICY_PPCP_MAX_CONN_INT);
    assert(g_sd_mock.ppcp.slave_latency == POLICY_PPCP_SLAVE_LATENCY);
    assert(g_sd_mock.ppcp.conn_sup_timeout == POLICY_PPCP_CONN_SUP_TIMEOUT);

    assert(g_sd_mock.svc_cnt == 3U);
    assert(g_sd_mock.svc_uuids[0] == 0x180AU && g_sd_mock.svc_uuids[1] == 0x180FU && g_sd_mock.svc_uuids[2] == 0x1812U);
    h_dis = g_sd_mock.svc_handles[0];
    h_bas = g_sd_mock.svc_handles[1];
    h_hids = g_sd_mock.svc_handles[2];
    assert(h_dis != 0U && h_bas != h_dis && h_hids != h_bas);

    assert(g_sd_mock.char_cnt == 13U);

    assert_char_spec(find_char_by_uuid(0x2A29U), 1U, 0U, 0U, 0U, 1U, 1U, 0U, 0U, false, 0U, 0U, (uint16_t)(sizeof(BOARD_MFG_NAME) - 1U));
    assert(find_char_by_uuid(0x2A29U)->svc_handle == h_dis);
    assert_char_spec(find_char_by_uuid(0x2A50U), 1U, 0U, 0U, 0U, 1U, 1U, 0U, 0U, false, 0U, 0U, 7U);
    assert(find_char_by_uuid(0x2A50U)->svc_handle == h_dis);
    assert_char_spec(find_char_by_handle(g_sd_mock.h_batt_val), 1U, 0U, 0U, 1U, 1U, 1U, 0U, 0U, true, 1U, 1U, 1U);
    assert(find_char_by_handle(g_sd_mock.h_batt_val)->svc_handle == h_bas);
    assert_char_spec(find_char_by_uuid(0x2A4AU), 1U, 0U, 0U, 0U, 1U, 1U, 0U, 0U, false, 0U, 0U, 4U);
    assert(find_char_by_uuid(0x2A4AU)->svc_handle == h_hids);
    assert_char_spec(find_char_by_uuid(0x2A4BU), 1U, 0U, 0U, 0U, 1U, 1U, 0U, 0U, false, 0U, 0U, g_sd_mock.report_map_len);
    assert(find_char_by_uuid(0x2A4BU)->svc_handle == h_hids);
    assert_char_spec(find_char_by_uuid(0x2A4CU), 0U, 1U, 0U, 0U, 0U, 0U, 1U, 2U, false, 0U, 0U, 1U);
    assert(find_char_by_uuid(0x2A4CU)->svc_handle == h_hids);
    assert_char_spec(find_char_by_handle(g_sd_mock.h_proto_mode_val), 1U, 1U, 0U, 0U, 1U, 1U, 1U, 2U, false, 0U, 0U, 1U);
    assert(find_char_by_handle(g_sd_mock.h_proto_mode_val)->svc_handle == h_hids);
    assert_char_spec(find_char_by_handle(g_sd_mock.h_boot_in_val), 1U, 0U, 0U, 1U, 1U, 2U, 0U, 0U, true, 1U, 2U, 8U);
    assert(find_char_by_handle(g_sd_mock.h_boot_in_val)->svc_handle == h_hids);
    assert_char_spec(find_char_by_handle(g_sd_mock.h_boot_out_val), 1U, 1U, 1U, 0U, 1U, 2U, 1U, 2U, false, 0U, 0U, 1U);
    assert(find_char_by_handle(g_sd_mock.h_boot_out_val)->svc_handle == h_hids);
    assert_char_spec(find_char_by_handle(g_sd_mock.h_kbd_in_val), 1U, 0U, 0U, 1U, 1U, 2U, 0U, 0U, true, 1U, 2U, 8U);
    assert(find_char_by_handle(g_sd_mock.h_kbd_in_val)->svc_handle == h_hids);
    assert_char_spec(find_char_by_handle(g_sd_mock.h_kbd_out_val), 1U, 1U, 1U, 0U, 1U, 2U, 1U, 2U, false, 0U, 0U, 1U);
    assert(find_char_by_handle(g_sd_mock.h_kbd_out_val)->svc_handle == h_hids);
    assert_char_spec(find_char_by_handle(g_sd_mock.h_sys_in_val), 1U, 0U, 0U, 1U, 1U, 2U, 0U, 0U, true, 1U, 2U, 2U);
    assert(find_char_by_handle(g_sd_mock.h_sys_in_val)->svc_handle == h_hids);
    assert_char_spec(find_char_by_handle(g_sd_mock.h_cons_in_val), 1U, 0U, 0U, 1U, 1U, 2U, 0U, 0U, true, 1U, 2U, 2U);
    assert(find_char_by_handle(g_sd_mock.h_cons_in_val)->svc_handle == h_hids);

    assert(g_sd_mock.desc_cnt == 4U);
    assert(g_sd_mock.descs[0].uuid == 0x2908U && g_sd_mock.descs[0].char_handle == g_sd_mock.h_kbd_in_val && g_sd_mock.descs[0].len == 2U && g_sd_mock.descs[0].data[0] == 1U && g_sd_mock.descs[0].data[1] == 1U);
    assert(g_sd_mock.descs[1].uuid == 0x2908U && g_sd_mock.descs[1].char_handle == g_sd_mock.h_kbd_out_val && g_sd_mock.descs[1].len == 2U && g_sd_mock.descs[1].data[0] == 1U && g_sd_mock.descs[1].data[1] == 2U);
    assert(g_sd_mock.descs[2].uuid == 0x2908U && g_sd_mock.descs[2].char_handle == g_sd_mock.h_sys_in_val && g_sd_mock.descs[2].len == 2U && g_sd_mock.descs[2].data[0] == 2U && g_sd_mock.descs[2].data[1] == 1U);
    assert(g_sd_mock.descs[3].uuid == 0x2908U && g_sd_mock.descs[3].char_handle == g_sd_mock.h_cons_in_val && g_sd_mock.descs[3].len == 2U && g_sd_mock.descs[3].data[0] == 3U && g_sd_mock.descs[3].data[1] == 1U);

    assert(g_sd_mock.sd_reset_calls == 0UL && g_sd_mock.nvic_reset_calls == 0UL);

    sd_mock_reset();
    uart_proto_test_reset();
    bond_store_test_reset(true);
    power_off_test_reset();
    uart_proto_init();
    bond_store_init();
    power_off_init();
    g_sd_mock.tx_power_err = NRF_ERROR_INTERNAL;
    ble_hid_init();
    assert(g_sd_mock.sd_reset_calls == 1UL);
}

static void pair_and_encrypt_ch0(const uint8_t ltk[16], uint16_t ediv, const uint8_t rand8[8]) {
    static const uint8_t peer_addr[6] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01 };
    static const uint8_t irk[16] = { 0xA5 };
    uart_cmd_t cmd;

    sd_mock_populate_peer_keys(ltk, ediv, rand8, peer_addr, irk);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_PAIR;
    ble_hid_handle_cmd(&cmd);
    push_gap_connected(1U);
    ble_hid_poll_events();
    push_gap_sec_params_req(1U);
    ble_hid_poll_events();
    sd_mock_set_cccd(g_sd_mock.h_kbd_in_cccd, 0x0001U);
    push_gap_auth_status(1U, BLE_GAP_SEC_STATUS_SUCCESS, true);
    ble_hid_poll_events();
    push_gap_conn_sec_update(1U, 1U, 2U);
    ble_hid_poll_events();
    (void)uart_proto_test_take_tx(0, 64U);
}

static void test_ble_hid_connection_isolation_sec_info_and_sys_attr(void) {
    static const uint8_t ltk[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    static const uint8_t rand8[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    static const uint8_t bad_rand[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x99 };
    static const uint8_t fake_sys[4] = { 0x01U, 0x02U, 0x03U, 0x04U };
    static const uint8_t cccd_on[2] = { 0x01U, 0x00U };
    uart_cmd_t cmd;
    uint8_t tx[64];
    uint16_t tx_n;

    reset_all(true);
    {
        static const uint8_t peer_addr[6] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01 };
        static const uint8_t irk[16] = { 0xA5 };
        sd_mock_populate_peer_keys(ltk, 0x1234U, rand8, peer_addr, irk);
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = UART_MSG_PAIR;
        ble_hid_handle_cmd(&cmd);
        push_gap_connected(1U);
        ble_hid_poll_events();
        push_gap_sec_params_req(1U);
        ble_hid_poll_events();
        assert(g_sd_mock.last_sec_params.bond == 1U && g_sd_mock.last_sec_params.mitm == 0U);
        assert(g_sd_mock.last_sec_params.lesc == 0U && g_sd_mock.last_sec_params.keypress == 0U);
        assert(g_sd_mock.last_sec_params.io_caps == BLE_GAP_IO_CAPS_NONE && g_sd_mock.last_sec_params.oob == 0U);
        assert(g_sd_mock.last_sec_params.min_key_size == 7U && g_sd_mock.last_sec_params.max_key_size == 16U);
        assert(g_sd_mock.last_sec_params.kdist_own.enc == 1U && g_sd_mock.last_sec_params.kdist_peer.id == 1U);

        push_gap_auth_status(1U, BLE_GAP_SEC_STATUS_SUCCESS, false);
        ble_hid_poll_events();
        assert(bond_store_get_slot(0U)->valid == 0U);
        push_gap_auth_status(1U, BLE_GAP_SEC_STATUS_PAIRING_NOT_SUPP, true);
        ble_hid_poll_events();
        assert(bond_store_get_slot(0U)->valid == 0U);

        sd_mock_set_cccd(g_sd_mock.h_kbd_in_cccd, 0x0001U);
        push_gap_auth_status(1U, BLE_GAP_SEC_STATUS_SUCCESS, true);
        ble_hid_poll_events();
        {
            const bond_slot_t *sl = bond_store_get_slot(0U);
            assert(sl->valid == 1U && sl->ediv == 0x1234U && sl->key_size == 16U);
            assert(memcmp(sl->ltk, ltk, 16U) == 0);
            assert(memcmp(sl->rand, rand8, 8U) == 0);
            assert(memcmp(sl->peer_addr, peer_addr, 6U) == 0);
        }

        push_gap_conn_sec_update(1U, 1U, 1U);
        ble_hid_poll_events();
        assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
        push_gap_conn_sec_update(1U, 2U, 2U);
        ble_hid_poll_events();
        assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

        g_sd_mock.conn_param_update_calls = 0UL;
        push_gap_conn_sec_update(1U, 1U, 2U);
        ble_hid_poll_events();
        assert(g_sd_mock.conn_param_update_calls == 1UL);
        (void)uart_proto_test_take_tx(0, 64U);
    }

    memcpy(g_sd_mock.stored_sys_attr, fake_sys, sizeof(fake_sys));
    g_sd_mock.stored_sys_attr_len = (uint16_t)sizeof(fake_sys);
    push_gatts_write(g_sd_mock.h_kbd_in_cccd, cccd_on, 2U);
    ble_hid_poll_events();
    assert(g_sd_mock.conn_param_update_calls == 1UL);
    assert(bond_store_get_slot(0U)->sys_attr_len == sizeof(fake_sys));

    push_gap_disconnected(1U);
    ble_hid_poll_events();

    push_gap_connected(2U);
    ble_hid_poll_events();
    g_sd_mock.sys_attr_get_calls = 0UL;
    push_gatts_write(g_sd_mock.h_kbd_in_cccd, cccd_on, 2U);
    ble_hid_poll_events();
    assert(g_sd_mock.sys_attr_get_calls == 0UL);
    assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    push_gap_conn_sec_update(2U, 1U, 2U);
    ble_hid_poll_events();
    assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_KEYBOARD;
    cmd.keys[0] = 0x04U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.hvx_log_cnt == 0U);

    push_gap_sec_info_req(2U, 0x1234U, rand8);
    ble_hid_poll_events();
    assert(g_sd_mock.sec_info_reply_had_enc);
    assert(g_sd_mock.last_sec_info_enc.ltk_len == 16U && memcmp(g_sd_mock.last_sec_info_enc.ltk, ltk, 16U) == 0);
    push_gap_sec_info_req(2U, 0x9999U, rand8);
    ble_hid_poll_events();
    assert(!g_sd_mock.sec_info_reply_had_enc);
    push_gap_conn_sec_update(2U, 1U, 2U);
    ble_hid_poll_events();
    assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    push_gap_sec_info_req(2U, 0x1234U, bad_rand);
    ble_hid_poll_events();
    assert(!g_sd_mock.sec_info_reply_had_enc);

    push_gap_disconnected(2U);
    ble_hid_poll_events();
    assert(g_sd_mock.sys_attr_get_calls == 0UL);

    sd_mock_set_cccd(g_sd_mock.h_kbd_in_cccd, 0x0000U);
    sd_mock_set_cccd(g_sd_mock.h_boot_in_cccd, 0x0000U);
    push_gap_connected(3U);
    ble_hid_poll_events();
    push_gap_sec_info_req(3U, 0x1234U, rand8);
    ble_hid_poll_events();
    g_sd_mock.sys_attr_set_calls = 0UL;
    push_gap_conn_sec_update(3U, 1U, 2U);
    ble_hid_poll_events();
    assert(g_sd_mock.sys_attr_set_calls == 1UL && g_sd_mock.stored_sys_attr_len == sizeof(fake_sys));
    assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    g_sd_mock.sys_attr_set_calls = 0UL;
    push_gatts_sys_attr_missing(3U);
    ble_hid_poll_events();
    assert(g_sd_mock.sys_attr_set_calls == 1UL && g_sd_mock.stored_sys_attr_len == sizeof(fake_sys));

    push_gatts_write(g_sd_mock.h_batt_cccd, cccd_on, 2U);
    ble_hid_poll_events();
    assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    sd_mock_set_cccd(g_sd_mock.h_boot_in_cccd, 0x0001U);
    push_gatts_write(g_sd_mock.h_boot_in_cccd, cccd_on, 2U);
    ble_hid_poll_events();
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[0] == 0xFDU && tx[1] == 0x02U && tx[2] == 0x00U && tx[3] == 0xFFU);

    push_gap_disconnected(3U);
    ble_hid_poll_events();
    sd_mock_set_cccd(g_sd_mock.h_boot_in_cccd, 0x0000U);
    push_gap_connected(4U);
    ble_hid_poll_events();
    push_gap_sec_info_req(4U, 0x1234U, rand8);
    ble_hid_poll_events();
    push_gap_conn_sec_update(4U, 1U, 2U);
    ble_hid_poll_events();
    assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
    sd_mock_set_cccd(g_sd_mock.h_kbd_in_cccd, 0x0001U);
    push_gatts_write(g_sd_mock.h_kbd_in_cccd, cccd_on, 2U);
    ble_hid_poll_events();
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[0] == 0xFDU && tx[1] == 0x02U && tx[2] == 0x00U && tx[3] == 0xFFU);
}

static void test_ble_hid_disconnect_adv_timeout_and_drop(void) {
    static const uint8_t ltk[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    static const uint8_t rand8[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    uart_cmd_t cmd;
    uint8_t tx[64];
    uint16_t tx_n;
    uint32_t addr_before;
    uint32_t adv_before;
    uint32_t disc_before;

    reset_all(true);
    pair_and_encrypt_ch0(ltk, 0x1234U, rand8);
    push_gap_disconnected(1U);
    ble_hid_poll_events();
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);

    addr_before = g_sd_mock.addr_set_calls;
    push_gap_connected(2U);
    ble_hid_poll_events();
    push_gap_disconnected(2U);
    ble_hid_poll_events();
    assert(g_sd_mock.addr_set_calls == addr_before);
    assert(g_sd_mock.adv_running);

    push_gap_connected(3U);
    ble_hid_poll_events();
    g_sd_mock.defer_disconnect_evt = true;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 1U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.addr_set_calls == addr_before);
    {
        uint32_t sec_before = g_sd_mock.sec_params_reply_calls;
        push_gap_sec_params_req(3U);
        ble_hid_poll_events();
        assert(g_sd_mock.sec_params_reply_calls == sec_before);
    }
    push_gap_disconnected(3U);
    ble_hid_poll_events();
    assert(g_sd_mock.addr_set_calls == addr_before + 1UL);
    assert(g_sd_mock.adv_running);

    addr_before = g_sd_mock.addr_set_calls;
    push_gap_connected(4U);
    ble_hid_poll_events();
    push_gap_disconnected(4U);
    ble_hid_poll_events();
    assert(g_sd_mock.addr_set_calls == addr_before);

    g_sd_mock.defer_disconnect_evt = false;
    push_gap_connected(5U);
    ble_hid_poll_events();
    bond_store_set_active_ch(2U);
    assert(bond_store_is_busy());
    ble_hid_prepare_sleep();
    assert(!ble_hid_is_connected() && !bond_store_is_busy() && !g_sd_mock.adv_running);
#if BOARD_NRF_LED
    assert(!power_off_test_led_state());
#endif
    ble_hid_resume_from_abort();
    assert(g_sd_mock.adv_running);

    push_gap_timeout_adv();
    ble_hid_poll_events();
    push_gap_timeout_adv();
    ble_hid_poll_events();
    assert(!g_sd_mock.adv_running);
    assert(ble_hid_tick_led() == 0UL);
#if BOARD_NRF_LED
    assert(!power_off_test_led_state());
#endif

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_SET_CH;
    cmd.channel = bond_store_get_active_ch();
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);

    {
        uint32_t adv_stops = g_sd_mock.adv_stop_calls;
        addr_before = g_sd_mock.addr_set_calls;
        adv_before = g_sd_mock.adv_start_calls;
        cmd.type = UART_MSG_PAIR;
        ble_hid_handle_cmd(&cmd);
        assert(g_sd_mock.adv_stop_calls > adv_stops && g_sd_mock.addr_set_calls == addr_before + 1UL);
        assert(g_sd_mock.adv_start_calls == adv_before + 1UL && g_sd_mock.adv_running);

        adv_stops = g_sd_mock.adv_stop_calls;
        addr_before = g_sd_mock.addr_set_calls;
        power_off_test_advance_ticks(POLICY_PAIR_WINDOW_TICKS);
        ble_hid_poll_events();
        assert(g_sd_mock.adv_stop_calls == adv_stops + 2UL && g_sd_mock.addr_set_calls == addr_before + 1UL && g_sd_mock.adv_running);

        g_sd_mock.adv_start_err = NRF_ERROR_BUSY;
        cmd.type = UART_MSG_PAIR;
        ble_hid_handle_cmd(&cmd);
        assert(!g_sd_mock.adv_running && ble_hid_tick_led() == 0UL);
        g_sd_mock.adv_start_err = NRF_SUCCESS;
        power_off_test_advance_ticks(POLICY_ADV_RETRY_TICKS);
        ble_hid_poll_events();
        assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);
        power_off_test_advance_ticks(POLICY_PAIR_WINDOW_TICKS);
        ble_hid_poll_events();

        assert(ble_hid_tick_led() == 100UL);
        power_off_test_advance_ticks(100UL);
        assert(ble_hid_tick_led() == 400UL);
        power_off_test_advance_ticks(400UL);
        assert(ble_hid_tick_led() == 100UL);

        cmd.type = UART_MSG_PAIR;
        ble_hid_handle_cmd(&cmd);
        push_gap_connected(6U);
        ble_hid_poll_events();
        addr_before = g_sd_mock.addr_set_calls;
        power_off_test_advance_ticks(POLICY_PAIR_WINDOW_TICKS);
        ble_hid_poll_events();
        ble_hid_poll_events();
        assert(!ble_hid_is_connected() && g_sd_mock.addr_set_calls == addr_before + 1UL && g_sd_mock.adv_running);
    }

    push_gap_timeout_adv();
    ble_hid_poll_events();
    push_gap_timeout_adv();
    ble_hid_poll_events();
    g_sd_mock.adv_start_err = NRF_ERROR_BUSY;
    power_off_cancel_wake();
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_KEYBOARD;
    cmd.keys[0] = 0x04U;
    ble_hid_handle_cmd(&cmd);
    assert(!g_sd_mock.adv_running);
    {
        uint32_t wake_at = 0UL;
        assert(power_off_test_wake_armed_at(&wake_at));
        assert(wake_at == ((power_off_ticks() + POLICY_ADV_RETRY_TICKS) & POLICY_TICK_MASK));
    }
    g_sd_mock.adv_start_err = NRF_SUCCESS;
    power_off_test_advance_ticks(POLICY_ADV_RETRY_TICKS);
    ble_hid_poll_events();
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);

    push_gap_timeout_adv();
    ble_hid_poll_events();
    push_gap_timeout_adv();
    ble_hid_poll_events();
    g_sd_mock.adv_start_err = NRF_ERROR_BUSY;
    ble_hid_handle_cmd(&cmd);
    g_sd_mock.adv_start_err = NRF_SUCCESS;
    adv_before = g_sd_mock.adv_start_calls;
    ble_hid_prepare_sleep();
    power_off_test_advance_ticks(POLICY_ADV_RETRY_TICKS);
    ble_hid_poll_events();
    assert(g_sd_mock.adv_start_calls == adv_before && !g_sd_mock.adv_running);
    ble_hid_resume_from_abort();
    push_gap_timeout_adv();
    ble_hid_poll_events();
    push_gap_timeout_adv();
    ble_hid_poll_events();
    adv_before = g_sd_mock.adv_start_calls;
    power_off_test_advance_ticks(POLICY_ADV_RETRY_TICKS);
    ble_hid_poll_events();
    assert(g_sd_mock.adv_start_calls == adv_before && !g_sd_mock.adv_running);

    reset_all(true);
    pair_and_encrypt_ch0(ltk, 0x1234U, rand8);
    push_gap_disconnected(1U);
    ble_hid_poll_events();

    g_sd_mock.defer_disconnect_evt = true;
    disc_before = g_sd_mock.disconnect_calls;
    push_gap_connected(2U);
    ble_hid_poll_events();
    power_off_cancel_wake();
    power_off_test_advance_ticks(policy_link_timeout_ticks(true) - 1UL);
    ble_hid_poll_events();
    assert(g_sd_mock.disconnect_calls == disc_before);
    {
        uint32_t wake_at = 0UL;
        assert(power_off_test_wake_armed_at(&wake_at));
    }
    power_off_test_advance_ticks(1UL);
    ble_hid_poll_events();
    assert(g_sd_mock.disconnect_calls == disc_before + 1UL);
    power_off_test_advance_ticks(10UL);
    ble_hid_poll_events();
    assert(g_sd_mock.disconnect_calls == disc_before + 1UL);
    push_gap_disconnected(2U);
    ble_hid_poll_events();

    disc_before = g_sd_mock.disconnect_calls;
    push_gap_connected(3U);
    ble_hid_poll_events();
    push_gap_sec_info_req(3U, 0x1234U, rand8);
    ble_hid_poll_events();
    push_gap_conn_sec_update(3U, 1U, 2U);
    ble_hid_poll_events();
    power_off_test_advance_ticks(policy_link_timeout_ticks(true) + 100UL);
    ble_hid_poll_events();
    assert(g_sd_mock.disconnect_calls == disc_before);

    (void)uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    g_sd_mock.hvx_log_cnt = 0U;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_PAIR;
    ble_hid_handle_cmd(&cmd);
    {
        uint32_t sec_before = g_sd_mock.sec_params_reply_calls;
        push_gap_sec_params_req(3U);
        ble_hid_poll_events();
        assert(g_sd_mock.sec_params_reply_calls == sec_before);
    }
    cmd.type = UART_MSG_KEYBOARD;
    cmd.keys[0] = 0x06U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.hvx_log_cnt == 0U);
    push_gap_disconnected(3U);
    ble_hid_poll_events();

    g_sd_mock.defer_disconnect_evt = false;
    push_gap_connected(4U);
    ble_hid_poll_events();
    assert(ble_hid_is_connected());
    ble_hid_prepare_sleep();
    assert(!ble_hid_is_connected() && !g_sd_mock.adv_running);
    ble_hid_resume_from_abort();

    reset_all(true);
    pair_and_encrypt_ch0(ltk, 0x1234U, rand8);
    g_sd_mock.defer_disconnect_evt = true;
    g_sd_mock.hvx_log_cnt = 0U;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_UNPAIR;
    ble_hid_handle_cmd(&cmd);
    {
        uint32_t sec_before = g_sd_mock.sec_params_reply_calls;
        push_gap_sec_params_req(1U);
        ble_hid_poll_events();
        assert(g_sd_mock.sec_params_reply_calls == sec_before);
    }
    cmd.type = UART_MSG_QUERY_MODE;
    ble_hid_handle_cmd(&cmd);
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 4U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == 0x00U && tx[3] == 0xFFU);
    cmd.type = UART_MSG_KEYBOARD;
    cmd.keys[0] = 0x07U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.hvx_log_cnt == 0U);
    push_gap_disconnected(1U);
    ble_hid_poll_events();
    g_sd_mock.defer_disconnect_evt = false;
}

static void test_ble_hid_report_hold_allowed_and_refused(void) {
    static const uint8_t ltk[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    static const uint8_t rand8[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    uart_cmd_t cmd;

    reset_all(true);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_KEYBOARD;
    cmd.keys[0] = 0x09U;
    ble_hid_handle_cmd(&cmd);
    pair_and_encrypt_ch0(ltk, 0x1234U, rand8);
    assert(g_sd_mock.hvx_log_cnt == 0U);

    push_gap_disconnected(1U);
    ble_hid_poll_events();
    power_off_cancel_wake();
    cmd.keys[0] = 0x0AU;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.hvx_log_cnt == 0U);
    ble_hid_poll_events();
    {
        uint32_t wake_at = 0UL;
        assert(power_off_test_wake_armed_at(&wake_at));
        assert(wake_at == ((power_off_ticks() + POLICY_REPORT_HOLD_TICKS) & POLICY_TICK_MASK));
    }

    push_gap_connected(2U);
    ble_hid_poll_events();
    push_gap_sec_info_req(2U, 0x1234U, rand8);
    ble_hid_poll_events();
    push_gap_conn_sec_update(2U, 1U, 2U);
    ble_hid_poll_events();
    assert(g_sd_mock.hvx_log_cnt == 1U && g_sd_mock.hvx_log[0].data[2] == 0x0AU);

    push_gap_disconnected(2U);
    ble_hid_poll_events();
    g_sd_mock.hvx_log_cnt = 0U;
    ble_hid_prepare_sleep();
    cmd.keys[0] = 0x0BU;
    ble_hid_handle_cmd(&cmd);
    ble_hid_resume_from_abort();
    push_gap_connected(3U);
    ble_hid_poll_events();
    push_gap_sec_info_req(3U, 0x1234U, rand8);
    ble_hid_poll_events();
    push_gap_conn_sec_update(3U, 1U, 2U);
    ble_hid_poll_events();
    assert(g_sd_mock.hvx_log_cnt == 0U);
    push_gap_disconnected(3U);
    ble_hid_poll_events();
}

#if defined(ENABLE_RF24) && ENABLE_RF24
static void test_ble_hid_rf24_switching_and_boot(void) {
    static const uint8_t ltk[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    static const uint8_t rand8[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    uart_cmd_t cmd;
    uint8_t tx[64];
    uint16_t tx_n;
    uint32_t adv_before;
    uint32_t disc_before;

    reset_all(true);
    disc_before = g_sd_mock.disconnect_calls;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_RF_24G;
    ble_hid_handle_cmd(&cmd);
    assert(ble_hid_is_rf24_active());
    assert(!g_sd_mock.sd_enabled);
    assert(g_sd_mock.disconnect_calls == disc_before);
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == UART_MODE_RF24);

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_QUERY_MODE;
    ble_hid_handle_cmd(&cmd);
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[1] == 0x03U && tx[2] == UART_MODE_RF24);

    cmd.type = UART_MSG_BATTERY;
    cmd.battery_pct = 75U;
    ble_hid_handle_cmd(&cmd);

    cmd.type = UART_MSG_KEYBOARD;
    cmd.keys[0] = 0x04U;
    ble_hid_handle_cmd(&cmd);
    ble_hid_poll_events();
#if RF24_RECEIVER_OLD
    assert(g_rf24_mock.tx_calls >= 1UL && g_rf24_mock.last_tx_len == 8U && g_rf24_mock.last_tx[2] == 0x04U);
#endif

    cmd.type = UART_MSG_CONSUMER;
    cmd.usage16 = 0x00E9U;
    ble_hid_handle_cmd(&cmd);

#if !RF24_RECEIVER_OLD
    {
        rf24_nv_state_t nv;
        uint32_t tx_before;

        memset(&nv, 0, sizeof(nv));
        nv.magic = RF24_NV_MAGIC;
        nv.version = RF24_NV_VERSION;
        nv.rx_type = (uint8_t)RF24_RX_LOGITECH_UNIFYING;
        nv.paired = 1U;
        nv.mode_rf24 = 1U;
        nv.rf_addr[0] = 0x11U;
        nv.rf_addr[1] = 0x22U;
        nv.rf_addr[2] = 0x33U;
        nv.rf_addr[3] = 0x44U;
        nv.rf_addr[4] = 0x55U;
        nv.link_key[0] = 0xAAU;
        nv.counter_checkpoint = 64UL;
        nv.crc32 = rf24_crc32(&nv, offsetof(rf24_nv_state_t, crc32));
        g_rf24_mock.nv = nv;
        g_rf24_mock.has_nv = true;
        ble_hid_prepare_sleep();
        ble_hid_resume_from_abort();
        tx_before = g_rf24_mock.tx_calls;
        cmd.type = UART_MSG_CONSUMER;
        cmd.usage16 = 0x00E9U;
        ble_hid_handle_cmd(&cmd);
        assert(g_rf24_mock.tx_calls > tx_before);
        assert(g_rf24_mock.last_tx_len == 10U && g_rf24_mock.last_tx[1] == 0xC3U && g_rf24_mock.last_tx[2] == 0xE9U && g_rf24_mock.last_tx[3] == 0x00U);
        tx_before = g_rf24_mock.tx_calls;
        cmd.usage16 = 0x0000U;
        ble_hid_handle_cmd(&cmd);
        assert(g_rf24_mock.tx_calls > tx_before);
        assert(g_rf24_mock.last_tx_len == 10U && g_rf24_mock.last_tx[1] == 0xC3U && g_rf24_mock.last_tx[2] == 0x00U && g_rf24_mock.last_tx[3] == 0x00U);
    }
#endif

    cmd.type = UART_MSG_PAIR;
    ble_hid_handle_cmd(&cmd);
    g_rf24_mock.now_ms += 50UL;
    ble_hid_poll_events();
#if !RF24_RECEIVER_OLD
    assert(g_rf24_mock.tx_calls >= 1UL);
#endif
    cmd.type = UART_MSG_UNPAIR;
    ble_hid_handle_cmd(&cmd);
#if !RF24_RECEIVER_OLD
    assert(g_rf24_mock.has_nv && g_rf24_mock.nv.paired == 0U && g_rf24_mock.nv.mode_rf24 == 1U);
#endif

#if RF24_RECEIVER_OLD && BOARD_NRF_LED
    (void)ble_hid_tick_led();
    assert(power_off_test_led_state());
#endif
    adv_before = g_sd_mock.adv_start_calls;
    ble_hid_prepare_sleep();
#if BOARD_NRF_LED
    assert(!power_off_test_led_state());
#endif
    ble_hid_resume_from_abort();
    assert(ble_hid_is_rf24_active());
    assert(g_sd_mock.adv_start_calls == adv_before && !g_sd_mock.adv_running);

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 2U;
    ble_hid_handle_cmd(&cmd);
    assert(!ble_hid_is_rf24_active());
    assert(ble_hid_is_sd_enabled());
    assert(bond_store_get_active_ch() == 2U);

    reset_all(true);
    pair_and_encrypt_ch0(ltk, 0x1234U, rand8);
    disc_before = g_sd_mock.disconnect_calls;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_RF_24G;
    ble_hid_handle_cmd(&cmd);
    assert(ble_hid_is_rf24_active() && g_sd_mock.disconnect_calls == disc_before + 1UL);

    ble_hid_prepare_sleep();
    sd_mock_reset();
    rf24_mock_reset();
    uart_proto_test_reset();
    bond_store_test_reset(true);
    power_off_test_reset();
    uart_proto_init();
    bond_store_init();
    power_off_init();
    stub_power.GPREGRET = (uint32_t)rf24_boot_mode_encode(true);
    ble_hid_init();
    assert(ble_hid_is_rf24_active());
    assert(!ble_hid_is_sd_enabled());
    ble_hid_poll_events();
#if !RF24_RECEIVER_OLD
    assert(g_rf24_mock.tx_calls == 0UL);
    cmd.type = UART_MSG_PAIR;
    ble_hid_handle_cmd(&cmd);
    assert(ble_hid_tick_led() > 0UL);
#else
    g_rf24_mock.next_tx_err = RF24_ERR_TX_NO_ACK;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_KEYBOARD;
    cmd.keys[0] = 0x05U;
    ble_hid_handle_cmd(&cmd);
    assert(ble_hid_tick_led() > 0UL);
    g_rf24_mock.next_tx_err = RF24_OK;
#endif

    ble_hid_prepare_sleep();
    assert(ble_hid_tick_led() == 0UL);
    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 0U;
    ble_hid_handle_cmd(&cmd);
    assert(!ble_hid_is_rf24_active() && ble_hid_tick_led() > 0UL);

#if !RF24_RECEIVER_OLD
    sd_mock_reset();
    rf24_mock_reset();
    uart_proto_test_reset();
    bond_store_test_reset(true);
    power_off_test_reset();
    uart_proto_init();
    bond_store_init();
    power_off_init();
    g_rf24_mock.fail_aes = true;
    stub_power.GPREGRET = (uint32_t)rf24_boot_mode_encode(true);
    ble_hid_init();
    assert(!ble_hid_is_rf24_active() && ble_hid_is_sd_enabled());
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 4U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == 0x00U && tx[3] == 0xFFU);

    ble_hid_prepare_sleep();
    assert(!g_sd_mock.adv_running);
    (void)uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_RF_24G;
    ble_hid_handle_cmd(&cmd);
    assert(!ble_hid_is_rf24_active() && ble_hid_is_sd_enabled() && g_sd_mock.adv_running);
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 4U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == 0x00U && tx[3] == 0xFFU);
#endif
}
#endif

static void test_uncovered_common_nrf51_symbols(void) {
    uart_parser_t p;
    uart_cmd_t cmd;
    wake_sched_t ws;
    uint32_t arm_at = 0UL;
    report_fifo_t rf;
    uint8_t rep[REPORT_FIFO_REPORT_LEN];
    power_off_state_t ps;
    uint32_t wake_ticks = 0UL;
    uint8_t tx[32];
    static const uint8_t frame[5] = { 0xFDU, 0x10U, 0x00U, 0x00U, 0xFFU };
    size_t i;

    uart_proto_test_reset();
    assert(!uart_proto_parser_feed(0, 0xFDU, &cmd));
    assert(!uart_proto_is_inited());
    uart_proto_init();
    assert(uart_proto_is_inited());
    assert(uart_proto_write(frame, 5U));
    assert(uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx)) == 5U);
    uart_proto_test_inject_rx(frame, 3U);
    assert(!uart_proto_is_idle());
    uart_proto_deinit();
    assert(uart_proto_is_idle() && !uart_proto_pop_cmd(&cmd));
    uart_proto_init();
    assert(uart_proto_is_idle());
    {
        static const uint8_t b99[5] = { 0xFDU, 0x0DU, 99U, 0x00U, 0xFFU };
        static const uint8_t b100[5] = { 0xFDU, 0x0DU, 100U, 0x00U, 0xFFU };
        static const uint8_t b101[5] = { 0xFDU, 0x0DU, 101U, 0x00U, 0xFFU };
        uart_proto_test_inject_rx(b99, 5U);
        assert(uart_proto_pop_cmd(&cmd) && cmd.type == UART_MSG_BATTERY && cmd.battery_pct == 99U);
        uart_proto_test_inject_rx(b100, 5U);
        assert(uart_proto_pop_cmd(&cmd) && cmd.type == UART_MSG_BATTERY && cmd.battery_pct == 100U);
        uart_proto_test_inject_rx(b101, 5U);
        assert(uart_proto_pop_cmd(&cmd) && cmd.type == UART_MSG_BATTERY && cmd.battery_pct == 100U);
    }
    power_off_test_reset();
    power_off_init();
    uart_proto_service_idle(power_off_ticks() + POLICY_UART_IDLE_TICKS);
    assert(uart_proto_is_suspended());
    assert(!power_off_test_wake_armed_at(&arm_at));
    uart_proto_on_rx_sense();
    assert(!uart_proto_is_suspended());

    uart_proto_parser_init(&p);
    assert(uart_proto_parser_is_idle(&p));
    for (i = 0U; i < 4U; ++i) {
        assert(!uart_proto_parser_feed_tick(&p, frame[i], 10UL, &cmd));
        assert(!uart_proto_parser_is_idle(&p));
    }
    assert(uart_proto_parser_feed(&p, frame[4], &cmd) && cmd.type == UART_MSG_QUERY_MODE);
    assert(uart_proto_parser_is_idle(&p));

    assert(!uart_proto_parser_feed_tick(&p, 0xFDU, 100UL, &cmd));
    assert(!uart_proto_parser_expire(&p, 100UL + UART_PARSER_STALE_TICKS - 1UL));
    assert(uart_proto_parser_expire(&p, 100UL + UART_PARSER_STALE_TICKS));
    assert(uart_proto_parser_is_idle(&p) && p.bad_frames == 1UL);

    memset(&ws, 0, sizeof(ws));
    assert(wake_sched_request(&ws, 100UL, 50UL, &arm_at) && arm_at == 150UL);
    assert(!wake_sched_request(&ws, 100UL, 80UL, &arm_at));
    assert(wake_sched_request(&ws, 100UL, 20UL, &arm_at) && arm_at == 120UL);
    wake_sched_fired(&ws);
    assert(!ws.armed);
    assert(wake_sched_request(&ws, 100UL, 20UL, &arm_at));
    wake_sched_cancel(&ws);
    assert(!ws.armed);

    report_fifo_clear(&rf);
    memset(rep, 0, sizeof(rep));
    rep[2] = 0x04U;
    assert(report_fifo_push(&rf, rep, 100UL));
    rep[2] = 0x00U;
    assert(report_fifo_push(&rf, rep, 200UL));
    assert(report_fifo_front_at(&rf) == 100UL);
    report_fifo_drop_expired(&rf, 100UL + POLICY_REPORT_HOLD_TICKS);
    assert(report_fifo_len(&rf) == 1U && report_fifo_front_at(&rf) == 200UL);

    power_off_test_reset();
    power_off_init();
    power_off_schedule_wake(20UL);
    assert(power_off_test_wake_armed_at(&arm_at));
    power_off_cancel_wake();
    assert(!power_off_test_wake_armed_at(&arm_at));
    power_off_abort_cleanup();

    power_off_sm_reset(&ps);
    assert(!power_off_sm_step(&ps, false, 10UL, true, false, &wake_ticks));
    assert(wake_ticks == POWER_OFF_DEBOUNCE_TICKS);
    assert(!power_off_sm_step(&ps, true, 15UL, true, false, &wake_ticks));
    assert(ps.sleep_aborts == 1UL);
    assert(!power_off_sm_step(&ps, false, 20UL, true, false, &wake_ticks));
    wake_ticks = 0UL;
    assert(!power_off_sm_step(&ps, false, 20UL + POWER_OFF_DEBOUNCE_TICKS, false, false, &wake_ticks));
    assert(wake_ticks == 5UL);
    assert(power_off_sm_step(&ps, false, 20UL + POWER_OFF_DEBOUNCE_TICKS, true, false, &wake_ticks));
    assert(ps.sleep_attempts == 1UL);

    power_off_test_reset();
    power_off_init();
    power_off_test_set_wk(true);
    assert(!power_off_should_sleep(true, false));
    assert(!power_off_test_wake_armed_at(&arm_at));

    bond_store_test_reset(true);
    bond_store_init();
    {
        bond_slot_t slot;
        static const uint8_t sys_ok[4] = { 0x11U, 0x22U, 0x33U, 0x44U };
        static const uint8_t sys_big[BOND_SYS_ATTR_MAX + 1U] = { 0x55U };

        memset(&slot, 0, sizeof(slot));
        slot.valid = 1U;
        bond_store_set_slot(BOND_SLOTS, &slot);
        bond_store_set_slot(0U, 0);
        assert(!bond_store_is_busy());
        bond_store_set_slot(0U, &slot);
        assert(bond_store_is_busy());
        bond_store_poll();
        assert(!bond_store_is_busy());

        bond_store_update_sys_attr(0U, sys_ok, 0U);
        bond_store_update_sys_attr(0U, sys_big, (uint16_t)(BOND_SYS_ATTR_MAX + 1U));
        bond_store_update_sys_attr(BOND_SLOTS, sys_ok, 4U);
        bond_store_update_sys_attr(0U, 0, 4U);
        assert(!bond_store_is_busy() && bond_store_get_slot(0U)->sys_attr_len == 0U);

        bond_store_update_sys_attr(0U, sys_ok, 4U);
        assert(bond_store_is_busy() && bond_store_get_slot(0U)->sys_attr_len == 4U);
        bond_store_poll();
        assert(!bond_store_is_busy());

        {
            uint8_t cur_page = bond_store_test_current_page();
            uint8_t prev_page = (uint8_t)((cur_page + NV_PAGE_COUNT - 1U) % NV_PAGE_COUNT);
            uint8_t *raw = bond_store_test_flash_ptr();
            raw[(uint32_t)cur_page * NV_PAGE_SIZE + 8U] ^= 0x01U;
            bond_store_init();
            assert(bond_store_get_slot(0U)->valid == 1U && bond_store_get_slot(0U)->sys_attr_len == 0U);
            raw[(uint32_t)prev_page * NV_PAGE_SIZE + 8U] ^= 0x01U;
            bond_store_init();
            assert(bond_store_get_slot(0U)->valid == 0U);
        }

        bond_store_test_reset(true);
        bond_store_init();
        bond_store_set_active_ch(2U);
        bond_store_test_set_sync_fail(true);
        for (i = 0U; i < 6U; ++i) {
            bond_store_poll();
        }
        assert(!bond_store_is_busy());
        bond_store_test_set_sync_fail(false);
        bond_store_set_active_ch(0U);
        bond_store_poll();
        assert(!bond_store_is_busy() && bond_store_get_active_ch() == 0U);
    }
    bond_store_set_active_ch(1U);
    assert(bond_store_is_busy());
    bond_store_test_set_fail_next_op(true);
    bond_store_poll();
    assert(bond_store_is_busy());
    bond_store_poll();
    assert(!bond_store_is_busy());
    bond_store_on_sys_evt(3U);
    assert(!bond_store_is_busy());

#if BOARD_WK_PULSE
    {
        static const uint8_t sleep_pkt[5] = { 0xFDU, 0x12U, 0x5AU, 0xA5U, 0xFFU };
        static const uint8_t bad_sleep[5] = { 0xFDU, 0x12U, 0x00U, 0xA5U, 0xFFU };
        uart_proto_test_reset();
        uart_proto_init();
        uart_proto_test_inject_rx(bad_sleep, (uint16_t)sizeof(bad_sleep));
        assert(!uart_proto_pop_cmd(&cmd));
        uart_proto_test_inject_rx(sleep_pkt, (uint16_t)sizeof(sleep_pkt));
        assert(uart_proto_pop_cmd(&cmd) && cmd.type == UART_MSG_SLEEP);
    }
#endif

    reset_all(true);
    SWI2_IRQHandler();
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_PAIR;
    ble_hid_handle_cmd(&cmd);
    assert(ble_hid_tick_led() <= 100UL);
    power_off_test_advance_ticks(POLICY_PAIR_WINDOW_TICKS);
    ble_hid_poll_events();
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_PAIR;
    ble_hid_handle_cmd(&cmd);
    push_gap_connected(7U);
    ble_hid_poll_events();
    assert(ble_hid_is_connected());
    power_off_test_advance_ticks(POLICY_PAIR_WINDOW_TICKS);
    ble_hid_poll_events();
    assert(g_sd_mock.disconnect_calls >= 1UL);

    reset_all(true);
    {
        ble_evt_t ev;
        uint8_t cccd[2] = { 0x01U, 0x00U };
        uint32_t sys_before = g_sd_mock.sys_attr_set_calls;
        push_gap_connected(9U);
        ble_hid_poll_events();
        push_gap_sec_params_req(9U);
        ble_hid_poll_events();
        assert(g_sd_mock.last_sec_status == BLE_GAP_SEC_STATUS_SUCCESS);
        memset(&ev, 0, sizeof(ev));
        ev.header.evt_id = BLE_GATTS_EVT_SYS_ATTR_MISSING;
        ev.evt.gatts_evt.conn_handle = 9U;
        sd_mock_push_ble_evt(&ev);
        ble_hid_poll_events();
        assert(g_sd_mock.sys_attr_set_calls == sys_before + 1UL && g_sd_mock.stored_sys_attr_len == 0U);
        push_gatts_write(g_sd_mock.h_kbd_in_cccd, cccd, 2U);
        ble_hid_poll_events();
        assert(ble_hid_is_connected());
        push_gap_disconnected(9U);
        ble_hid_poll_events();
    }
}

static void test_ble_hid_round3_contracts(void) {
    static const uint8_t ltk[16] = { 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
                                     0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F };
    static const uint8_t rand8[8] = { 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28 };
    static const uint8_t peer_addr[6] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF };
    static const uint8_t irk[16] = { 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 1, 2, 3, 4, 5, 6 };
    uart_cmd_t cmd;
    uint32_t wake_at = 0UL;
    uint32_t t0;
    uint32_t addr_before;
    uint32_t disc_before;
    uint8_t ch;

    reset_all(true);
    assert(g_sd_mock.power_mode_set_calls == 1UL && g_sd_mock.last_power_mode == NRF_POWER_MODE_LOWPWR);
    assert(g_sd_mock.dcdc_mode_set_calls == 1UL && g_sd_mock.last_dcdc_mode == NRF_POWER_DCDC_DISABLE);

    for (ch = 0U; ch < BOND_SLOTS; ++ch) {
        uint8_t expected[13U + (BOARD_NAME_LEN + 2U)];
        if (ch > 0U) {
            memset(&cmd, 0, sizeof(cmd));
            cmd.type = UART_MSG_SET_CH;
            cmd.channel = ch;
            ble_hid_handle_cmd(&cmd);
        }
        expected[0] = 2U;
        expected[1] = BLE_GAP_AD_TYPE_FLAGS;
        expected[2] = BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE;
        expected[3] = 3U;
        expected[4] = BLE_GAP_AD_TYPE_16BIT_SERVICE_UUID_COMPLETE;
        expected[5] = 0x12U;
        expected[6] = 0x18U;
        expected[7] = 3U;
        expected[8] = BLE_GAP_AD_TYPE_APPEARANCE;
        expected[9] = 0xC1U;
        expected[10] = 0x03U;
        expected[11] = (uint8_t)((BOARD_NAME_LEN + 2U) + 1U);
        expected[12] = BLE_GAP_AD_TYPE_COMPLETE_LOCAL_NAME;
        memcpy(&expected[13], BOARD_NAME "-1", (BOARD_NAME_LEN + 2U));
        expected[13U + (BOARD_NAME_LEN + 2U) - 1U] = (uint8_t)('1' + ch);
        assert(g_sd_mock.adv_data_len == (uint8_t)sizeof(expected));
        assert(memcmp(g_sd_mock.adv_data, expected, sizeof(expected)) == 0);
    }

    reset_all(true);
    power_off_cancel_wake();
    t0 = power_off_ticks();
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_PAIR;
    ble_hid_handle_cmd(&cmd);
    assert(power_off_test_wake_armed_at(&wake_at));
    assert(wake_at == ((t0 + POLICY_PAIR_WINDOW_TICKS) & POLICY_TICK_MASK));
    power_off_cancel_wake();
    power_off_test_advance_ticks(10UL);
    ble_hid_poll_events();
    assert(power_off_test_wake_armed_at(&wake_at));
    assert(wake_at == ((t0 + POLICY_PAIR_WINDOW_TICKS) & POLICY_TICK_MASK));

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 1U;
    ble_hid_handle_cmd(&cmd);
    addr_before = g_sd_mock.addr_set_calls;
    power_off_test_advance_ticks(POLICY_PAIR_WINDOW_TICKS + 10UL);
    ble_hid_poll_events();
    assert(g_sd_mock.addr_set_calls == addr_before);

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_PAIR;
    ble_hid_handle_cmd(&cmd);
    sd_mock_populate_peer_keys(ltk, 0x4321U, rand8, peer_addr, irk);
    push_gap_connected(10U);
    ble_hid_poll_events();
    push_gap_sec_params_req(10U);
    ble_hid_poll_events();
    push_gap_auth_status(10U, BLE_GAP_SEC_STATUS_SUCCESS, true);
    ble_hid_poll_events();
    push_gap_conn_sec_update(10U, 1U, 2U);
    ble_hid_poll_events();
    disc_before = g_sd_mock.disconnect_calls;
    power_off_test_advance_ticks(POLICY_PAIR_WINDOW_TICKS + 10UL);
    ble_hid_poll_events();
    assert(ble_hid_is_connected() && g_sd_mock.disconnect_calls == disc_before);

    sd_mock_set_cccd(g_sd_mock.h_kbd_in_cccd, 0x0001U);
    sd_mock_set_cccd(g_sd_mock.h_cons_in_cccd, 0x0001U);
    g_sd_mock.hvx_log_cnt = 0U;
    {
        static const uint8_t cons_wire[5] = { 0xFDU, UART_CMD_CONSUMER, 0x23U, 0x02U, 0xFFU };
        uart_proto_test_inject_rx(cons_wire, 5U);
        assert(uart_proto_pop_cmd(&cmd));
        assert(cmd.type == UART_MSG_CONSUMER && cmd.usage16 == 0x0223U);
        ble_hid_handle_cmd(&cmd);
        assert(g_sd_mock.hvx_log_cnt == 1U);
        assert(g_sd_mock.hvx_log[0].handle == g_sd_mock.h_cons_in_val);
        assert(g_sd_mock.hvx_log[0].len == 2U);
        assert(g_sd_mock.hvx_log[0].data[0] == 0x23U && g_sd_mock.hvx_log[0].data[1] == 0x02U);
    }
    push_gap_disconnected(10U);
    ble_hid_poll_events();

    push_gap_timeout_adv();
    ble_hid_poll_events();
    push_gap_timeout_adv();
    ble_hid_poll_events();
    assert(!g_sd_mock.adv_running);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_CONSUMER;
    cmd.usage16 = 0x00E9U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);

    push_gap_timeout_adv();
    ble_hid_poll_events();
    push_gap_timeout_adv();
    ble_hid_poll_events();
    assert(!g_sd_mock.adv_running);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_SYSTEM;
    cmd.usage16 = 0x0001U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);

    push_gap_timeout_adv();
    ble_hid_poll_events();
    push_gap_timeout_adv();
    ble_hid_poll_events();
    assert(!g_sd_mock.adv_running);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_UNPAIR;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.adv_running && g_sd_mock.adv_fast);

    {
        bond_record_t rec;
        bond_slot_t slot;
        static const uint8_t sa1[4] = { 0x11U, 0x22U, 0x33U, 0x44U };
        static const uint8_t sa2[4] = { 0x11U, 0x22U, 0x33U, 0x55U };
        uint32_t erases_before;
        uint32_t erases_after;
        uint32_t seq_before;
        uint8_t p;

        bond_store_test_reset(true);
        bond_store_init();
        bond_store_set_active_ch(1U);
        bond_store_poll();
        assert(!bond_store_is_busy());
        memcpy(&rec, bond_store_test_flash_ptr() + ((uint32_t)bond_store_test_current_page() * NV_PAGE_SIZE), sizeof(rec));
        assert(rec.magic == BOND_STORE_MAGIC && rec.version == 1U && rec.active_ch == 1U && rec.seq == 1UL);
        assert(rec.crc32 == 0xF0258709UL);

        memset(&slot, 0, sizeof(slot));
        slot.valid = 1U;
        bond_store_set_slot(0U, &slot);
        bond_store_poll();

        erases_before = 0UL;
        for (p = 0U; p < NV_PAGE_COUNT; ++p) {
            erases_before += bond_store_test_erase_count(p);
        }
        bond_store_update_sys_attr(0U, sa1, 4U);
        assert(bond_store_is_busy());
        bond_store_poll();
        assert(!bond_store_is_busy());
        erases_after = 0UL;
        for (p = 0U; p < NV_PAGE_COUNT; ++p) {
            erases_after += bond_store_test_erase_count(p);
        }
        assert(erases_after == erases_before + 1UL);
        seq_before = bond_store_seq();

        bond_store_update_sys_attr(0U, sa1, 4U);
        assert(!bond_store_is_busy());
        bond_store_poll();
        erases_before = erases_after;
        erases_after = 0UL;
        for (p = 0U; p < NV_PAGE_COUNT; ++p) {
            erases_after += bond_store_test_erase_count(p);
        }
        assert(erases_after == erases_before && bond_store_seq() == seq_before);

        bond_store_update_sys_attr(0U, sa2, 4U);
        assert(bond_store_is_busy());
        bond_store_poll();
        erases_after = 0UL;
        for (p = 0U; p < NV_PAGE_COUNT; ++p) {
            erases_after += bond_store_test_erase_count(p);
        }
        assert(erases_after == erases_before + 1UL && bond_store_seq() == seq_before + 1UL);
    }

    {
        static const uint8_t partial[2] = { 0xFDU, 0x0CU };
        uint32_t t1;

        power_off_test_reset();
        power_off_init();
        uart_proto_test_reset();
        uart_proto_init();
        uart_proto_test_inject_rx(partial, 2U);
        assert(!uart_proto_is_idle());
        power_off_cancel_wake();
        t1 = power_off_ticks() + 5UL;
        uart_proto_service_idle(t1);
        assert(power_off_test_wake_armed_at(&wake_at));
        assert(wake_at == ((power_off_ticks() + POLICY_UART_IDLE_TICKS) & POLICY_TICK_MASK));

        uart_proto_deinit();
        power_off_test_advance_ticks(20UL);
        t1 = power_off_ticks();
        uart_proto_init();
        assert(uart_proto_is_idle());
        power_off_cancel_wake();
        power_off_test_advance_ticks(10UL);
        uart_proto_service_idle(t1 + 10UL);
        assert(!uart_proto_is_suspended());
        assert(power_off_test_wake_armed_at(&wake_at));
        assert(wake_at == ((t1 + POLICY_UART_IDLE_TICKS) & POLICY_TICK_MASK));
    }
}

#if defined(ENABLE_RF24) && ENABLE_RF24
static void test_ble_hid_rf24_round3_contracts(void) {
    uart_cmd_t cmd;
    uint8_t tx[32];
    uint16_t tx_n;
    uint32_t sd_dis_before;
    uint32_t uart_en_before;
    uint32_t gpiote_en_before;
    uint32_t rtc1_en_before;
    uint32_t tx_calls_before;
    uint32_t wake_at = 0UL;

    reset_all(true);
    g_sd_mock.nvic_enabled_mask = 0UL;
    sd_dis_before = g_sd_mock.sd_disable_calls;
    uart_en_before = g_sd_mock.nvic_enable_calls[(uint32_t)UART0_IRQn];
    gpiote_en_before = g_sd_mock.nvic_enable_calls[(uint32_t)GPIOTE_IRQn];
    rtc1_en_before = g_sd_mock.nvic_enable_calls[(uint32_t)RTC1_IRQn];
#if !RF24_RECEIVER_OLD
    memset(&g_rf24_mock.nv, 0, sizeof(g_rf24_mock.nv));
    g_rf24_mock.nv.magic = RF24_NV_MAGIC;
    g_rf24_mock.nv.version = RF24_NV_VERSION;
    g_rf24_mock.nv.rx_type = (uint8_t)RF24_RX_LOGITECH_UNIFYING;
    g_rf24_mock.nv.paired = 1U;
    g_rf24_mock.nv.mode_rf24 = 0U;
    g_rf24_mock.nv.rf_addr[0] = 0xAAU;
    g_rf24_mock.nv.rf_addr[1] = 0xBBU;
    g_rf24_mock.nv.rf_addr[2] = 0xCCU;
    g_rf24_mock.nv.rf_addr[3] = 0xDDU;
    g_rf24_mock.nv.rf_addr[4] = 0xEEU;
    g_rf24_mock.nv.link_key[0] = 0xAAU;
    g_rf24_mock.nv.counter_checkpoint = 64UL;
    g_rf24_mock.nv.crc32 = rf24_crc32(&g_rf24_mock.nv, offsetof(rf24_nv_state_t, crc32));
    g_rf24_mock.has_nv = true;
#endif
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_RF_24G;
    ble_hid_handle_cmd(&cmd);
    assert(ble_hid_is_rf24_active());
    assert(g_sd_mock.sd_disable_calls == sd_dis_before + 1UL);
    assert(g_sd_mock.nvic_enable_calls[(uint32_t)UART0_IRQn] == uart_en_before + 1UL);
    assert(g_sd_mock.nvic_enable_calls[(uint32_t)GPIOTE_IRQn] == gpiote_en_before + 1UL);
    assert(g_sd_mock.nvic_enable_calls[(uint32_t)RTC1_IRQn] == rtc1_en_before + 1UL);
    assert((g_sd_mock.nvic_enabled_mask & (1UL << (uint32_t)UART0_IRQn)) != 0UL);
    assert((g_sd_mock.nvic_enabled_mask & (1UL << (uint32_t)GPIOTE_IRQn)) != 0UL);
    assert((g_sd_mock.nvic_enabled_mask & (1UL << (uint32_t)RTC1_IRQn)) != 0UL);
    assert(rf24_boot_mode_decode((uint8_t)stub_power.GPREGRET));
    assert(g_rf24_mock.has_nv && g_rf24_mock.nv.mode_rf24 != 0U);

    (void)uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_QUERY_MODE;
    ble_hid_handle_cmd(&cmd);
    tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(tx_n == 8U && tx[0] == 0xFDU && tx[1] == 0x03U && tx[2] == UART_MODE_RF24 && tx[3] == 0xFFU);
    assert(tx[4] == 0xFDU && tx[5] == 0x01U && tx[6] == UART_TX_CAPS_OFF && tx[7] == 0xFFU);

#if !RF24_RECEIVER_OLD
    {
        static const uint8_t led_on[10] = { 0x00U, 0x0EU, 0x02U, 0U, 0U, 0U, 0U, 0U, 0U, 0xF0U };
        static const uint8_t led_off[10] = { 0x00U, 0x0EU, 0x00U, 0U, 0U, 0U, 0U, 0U, 0U, 0xF2U };

        memcpy(g_rf24_mock.ack_payload, led_on, 10U);
        g_rf24_mock.ack_len = 10U;
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = UART_MSG_KEYBOARD;
        cmd.keys[0] = 0x04U;
        ble_hid_handle_cmd(&cmd);
        ble_hid_poll_events();
        (void)uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = UART_MSG_QUERY_MODE;
        ble_hid_handle_cmd(&cmd);
        tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
        assert(tx_n == 8U && tx[1] == 0x03U && tx[2] == UART_MODE_RF24 && tx[5] == 0x01U && tx[6] == 0x01U);

        memcpy(g_rf24_mock.ack_payload, led_off, 10U);
        g_rf24_mock.ack_len = 10U;
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = UART_MSG_KEYBOARD;
        cmd.keys[0] = 0x00U;
        ble_hid_handle_cmd(&cmd);
        ble_hid_poll_events();
        (void)uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = UART_MSG_QUERY_MODE;
        ble_hid_handle_cmd(&cmd);
        tx_n = uart_proto_test_take_tx(tx, (uint16_t)sizeof(tx));
        assert(tx_n == 8U && tx[1] == 0x03U && tx[2] == UART_MODE_RF24 && tx[5] == 0x01U && tx[6] == UART_TX_CAPS_OFF);
        g_rf24_mock.ack_len = 0U;
    }
#endif

    ble_hid_prepare_sleep();
    power_off_cancel_wake();
    tx_calls_before = g_rf24_mock.tx_calls;
    g_rf24_mock.now_ms += 500UL;
    power_off_test_advance_ticks(500UL);
    ble_hid_poll_events();
    assert(ble_hid_tick_led() == 0UL);
    assert(!power_off_test_led_state());
    assert(g_rf24_mock.tx_calls == tx_calls_before);
    assert(!power_off_test_wake_armed_at(&wake_at));
    ble_hid_resume_from_abort();

    stub_power.GPREGRET = 0UL;
    ble_hid_init();
    assert(ble_hid_is_rf24_active());

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_SET_CH;
    cmd.channel = 0U;
    ble_hid_handle_cmd(&cmd);
    assert(!ble_hid_is_rf24_active());
    assert(!rf24_boot_mode_decode((uint8_t)stub_power.GPREGRET));
    assert(g_rf24_mock.has_nv && g_rf24_mock.nv.mode_rf24 == 0U);

    stub_power.GPREGRET = 0UL;
    ble_hid_init();
    assert(!ble_hid_is_rf24_active());
}
#endif

static uint16_t send_name_frame(uint8_t op, const char *text, uint8_t reply[64]) {
    uint8_t frame[UART_NAME_FRAME_LEN];
    uart_cmd_t cmd;

    memset(frame, 0, sizeof(frame));
    frame[0] = UART_FRAME_START;
    frame[1] = UART_CMD_BLE_NAME;
    frame[2] = op;
    memcpy(&frame[3], text, strlen(text));
    frame[UART_NAME_FRAME_LEN - 1U] = UART_FRAME_END;
    uart_proto_test_inject_rx(frame, (uint16_t)sizeof(frame));
    if (!uart_proto_pop_cmd(&cmd)) {
        return 0U;
    }
    assert(cmd.type == UART_MSG_BLE_NAME);
    (void)uart_proto_test_take_tx(reply, 64U);
    ble_hid_handle_cmd(&cmd);
    return uart_proto_test_take_tx(reply, 64U);
}

static void pump_bond_store(void) {
    uint8_t i;

    for (i = 0U; i < 8U && bond_store_is_busy(); ++i) {
        bond_store_poll();
    }
    assert(!bond_store_is_busy());
}

static void assert_gap_name(const char *text) {
    size_t len = strlen(text);

    assert(g_sd_mock.dev_name_len == len && memcmp(g_sd_mock.dev_name, text, len) == 0);
    assert(g_sd_mock.adv_data_len == 13U + len && g_sd_mock.adv_data[11] == len + 1U);
    assert(memcmp(&g_sd_mock.adv_data[13], text, len) == 0);
}

static void test_ble_name(void) {
    uint8_t reply[64];
    uint8_t zero[BLE_NAME_MAX] = { 0 };
    bond_slot_t slot;
    uint32_t addr_before;
    uint32_t seq;
    uint8_t *page;

    reset_all(true);
    assert_gap_name(BOARD_NAME "-1");
    assert(send_name_frame(UART_NAME_OP_READ, "", reply) == BLE_NAME_MAX + 3U);
    assert(reply[0] == UART_FRAME_START && reply[1] == UART_TX_FLAG_BLE_NAME && reply[18] == UART_FRAME_END);
    assert(memcmp(&reply[2], zero, BLE_NAME_MAX) == 0);
    assert(!bond_store_is_busy());

    memset(&slot, 0, sizeof(slot));
    slot.valid = 1U;
    slot.ltk[0] = 0x5AU;
    bond_store_set_slot(1U, &slot);
    addr_before = g_sd_mock.addr_set_calls;
    assert(send_name_frame(UART_NAME_OP_SET, "B\xC3\xA0n ph\xC3\xADm 12345", reply) == BLE_NAME_MAX + 3U);
    assert(memcmp(&reply[2], "B\xC3\xA0n ph\xC3\xADm 12345", BLE_NAME_MAX) == 0);
    assert_gap_name("B\xC3\xA0n ph\xC3\xADm 12345-1");
    assert(g_sd_mock.adv_data_len == 31U && g_sd_mock.addr_set_calls == addr_before && g_sd_mock.adv_running);
    pump_bond_store();
    seq = bond_store_seq();
    (void)send_name_frame(UART_NAME_OP_SET, "B\xC3\xA0n ph\xC3\xADm 12345", reply);
    assert(!bond_store_is_busy() && bond_store_seq() == seq);

    reset_all(false);
    assert_gap_name("B\xC3\xA0n ph\xC3\xADm 12345-1");
    assert(bond_store_get_slot(1U)->ltk[0] == 0x5AU);

    page = &bond_store_test_flash_ptr()[(size_t)bond_store_test_current_page() * NV_PAGE_SIZE];
    page[offsetof(bond_page_t, name)] ^= 0x01U;
    reset_all(false);
    assert_gap_name(BOARD_NAME "-1");
    assert(bond_store_get_slot(1U)->ltk[0] == 0x5AU);
    memset(&page[sizeof(bond_record_t)], 0xFF, sizeof(bond_page_t) - sizeof(bond_record_t));
    reset_all(false);
    assert_gap_name(BOARD_NAME "-1");
    assert(bond_store_get_slot(1U)->ltk[0] == 0x5AU);

    assert(send_name_frame(UART_NAME_OP_SET, "Desk", reply) == BLE_NAME_MAX + 3U);
    assert_gap_name("Desk-1");
    assert(send_name_frame(UART_NAME_OP_SET, "", reply) == BLE_NAME_MAX + 3U);
    assert_gap_name(BOARD_NAME "-1");
    assert(send_name_frame(2U, "Desk", reply) == 0U);
    assert(send_name_frame(UART_NAME_OP_SET, "a\x0E", reply) == 0U);
    assert(send_name_frame(UART_NAME_OP_SET, "a\x7F", reply) == 0U);
    assert(send_name_frame(UART_NAME_OP_SET, "a\xF5", reply) == 0U);
    assert_gap_name(BOARD_NAME "-1");

#if defined(ENABLE_RF24) && ENABLE_RF24
    {
        uart_cmd_t cmd;

        reset_all(false);
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = UART_MSG_RF_24G;
        ble_hid_handle_cmd(&cmd);
        assert(ble_hid_is_rf24_active());
        assert(send_name_frame(UART_NAME_OP_SET, "Radio", reply) == BLE_NAME_MAX + 3U);
        assert(memcmp(&reply[2], "Radio", 6U) == 0);
        assert(!bond_store_is_busy());
        bond_store_test_reset(false);
        bond_store_init();
        assert(memcmp(bond_store_get_name(), "Radio", 6U) == 0);
        assert(bond_store_get_slot(1U)->ltk[0] == 0x5AU);
        cmd.type = UART_MSG_SET_CH;
        cmd.channel = 2U;
        ble_hid_handle_cmd(&cmd);
        assert_gap_name("Radio-3");
    }
#endif
}

static bool send_radio_frame(uint8_t op, uint8_t key) {
    const uint8_t pkt[5] = { UART_FRAME_START, UART_CMD_RADIO_UPDATE, op, key, UART_FRAME_END };
    uart_cmd_t cmd;

    uart_proto_test_inject_rx(pkt, (uint16_t)sizeof(pkt));
    if (!uart_proto_pop_cmd(&cmd)) {
        return false;
    }
    assert(cmd.type == UART_MSG_RADIO_UPDATE && cmd.radio_op == op);
    ble_hid_handle_cmd(&cmd);
    return true;
}

static void check_radio_info(uint8_t state) {
    const uint8_t want[8] = {
        UART_FRAME_START, UART_TX_FLAG_RADIO_INFO, BOARD_ID, BOARD_RADIO_VERSION_MAJOR, BOARD_RADIO_VERSION_MINOR,
        BOARD_RADIO_VERSION_PATCH, state, UART_FRAME_END
    };
    uint8_t reply[64];

    (void)uart_proto_test_take_tx(reply, sizeof(reply));
    assert(send_radio_frame(RADIO_OP_INFO, RADIO_OP_KEY));
    assert(uart_proto_test_take_tx(reply, sizeof(reply)) == sizeof(want));
    assert(memcmp(reply, want, sizeof(want)) == 0);
}

static void test_radio_update(void) {
    memset(&radio_update_test_record, 0xFF, sizeof(radio_update_test_record));
    reset_all(true);
    radio_update_test_reset();
    check_radio_info(RADIO_STATE_NONE);
    assert(!send_radio_frame(RADIO_OP_ENTER, RADIO_OP_KEY));
    assert(!send_radio_frame(3U, 3U ^ RADIO_OP_KEY));
    assert(send_radio_frame(RADIO_OP_CONFIRM, RADIO_OP_CONFIRM ^ RADIO_OP_KEY));
    radio_update_poll();
    assert(g_sd_mock.sd_reset_calls == 0U && stub_power.GPREGRET == 0UL);

    radio_update_test_record.header.magic = RADIO_IMAGE_MAGIC;
    check_radio_info(RADIO_STATE_TRIAL);
    stub_power.GPREGRET = 0xA4UL;
    assert(send_radio_frame(RADIO_OP_CONFIRM, RADIO_OP_CONFIRM ^ RADIO_OP_KEY));
    radio_update_poll();
    assert(g_sd_mock.sd_reset_calls == 1U && stub_power.GPREGRET == RADIO_GPREGRET_CONFIRM);

    reset_all(true);
    radio_update_test_reset();
    radio_update_test_record.confirmed = RADIO_CONFIRM_MAGIC;
    check_radio_info(RADIO_STATE_CONFIRMED);
    bond_store_set_active_ch(1U);
    assert(send_radio_frame(RADIO_OP_ENTER, RADIO_OP_ENTER ^ RADIO_OP_KEY));
    radio_update_poll();
    assert(g_sd_mock.sd_reset_calls == 0U);
    pump_bond_store();
    radio_update_poll();
    assert(g_sd_mock.sd_reset_calls == 1U && stub_power.GPREGRET == RADIO_GPREGRET_ENTER);

#if defined(ENABLE_RF24) && ENABLE_RF24
    {
        uart_cmd_t cmd;

        reset_all(true);
        radio_update_test_reset();
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = UART_MSG_RF_24G;
        ble_hid_handle_cmd(&cmd);
        assert(ble_hid_is_rf24_active());
        check_radio_info(RADIO_STATE_CONFIRMED);
        assert(send_radio_frame(RADIO_OP_ENTER, RADIO_OP_ENTER ^ RADIO_OP_KEY));
        radio_update_poll();
        assert(g_sd_mock.nvic_reset_calls == 1U && g_sd_mock.sd_reset_calls == 0U);
        assert(stub_power.GPREGRET == RADIO_GPREGRET_ENTER);
        assert(!rf24_boot_mode_decode(RADIO_GPREGRET_ENTER) && !rf24_boot_mode_decode(RADIO_GPREGRET_CONFIRM));
        assert(nrf51_hal_nv_boot_rf24());
        cmd.type = UART_MSG_SET_CH;
        cmd.channel = 0U;
        ble_hid_handle_cmd(&cmd);
        assert(!ble_hid_is_rf24_active());
    }
#endif
    radio_update_test_reset();
}

static void test_idle_mode(void) {
    uart_parser_t p;
    uart_cmd_t cmd;
    uint8_t bad_key[5] = { 0xFDU, UART_CMD_IDLE_MODE, 0x01U, 0x00U, 0xFFU };
    uint8_t bad_val[5] = { 0xFDU, UART_CMD_IDLE_MODE, 0x02U, (uint8_t)(0x02U ^ UART_IDLE_KEY), 0xFFU };
    uint8_t ok_on[5] = { 0xFDU, UART_CMD_IDLE_MODE, 0x01U, (uint8_t)(0x01U ^ UART_IDLE_KEY), 0xFFU };
    uint8_t ok_off[5] = { 0xFDU, UART_CMD_IDLE_MODE, 0x00U, (uint8_t)(0x00U ^ UART_IDLE_KEY), 0xFFU };
    uint8_t i;

    assert(policy_conn_params_valid(
        POLICY_PPCP_RELAXED_MIN_CONN_INT,
        POLICY_PPCP_RELAXED_MAX_CONN_INT,
        POLICY_PPCP_RELAXED_SLAVE_LATENCY,
        POLICY_PPCP_RELAXED_CONN_SUP_TIMEOUT
    ));
    uart_proto_parser_init(&p);
    for (i = 0U; i < 5U; ++i) {
        assert(!uart_proto_parser_feed(&p, bad_key[i], &cmd));
    }
    for (i = 0U; i < 5U; ++i) {
        assert(!uart_proto_parser_feed(&p, bad_val[i], &cmd));
    }
    for (i = 0U; i < 5U; ++i) {
        bool done = uart_proto_parser_feed(&p, ok_on[i], &cmd);
        assert(done == (i == 4U));
    }
    assert(cmd.type == UART_MSG_IDLE_MODE && cmd.idle_relaxed);
    for (i = 0U; i < 5U; ++i) {
        bool done = uart_proto_parser_feed(&p, ok_off[i], &cmd);
        assert(done == (i == 4U));
    }
    assert(cmd.type == UART_MSG_IDLE_MODE && !cmd.idle_relaxed);

    reset_all(true);
    ble_hid_init();
    push_gap_connected(1U);
    ble_hid_poll_events();
    g_sd_mock.conn_param_update_calls = 0UL;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_IDLE_MODE;
    cmd.idle_relaxed = true;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.conn_param_update_calls == 1UL);
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.conn_param_update_calls == 1UL);
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_KEYBOARD;
    cmd.keys[0] = 0x04U;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.conn_param_update_calls == 2UL);

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_IDLE_MODE;
    cmd.idle_relaxed = true;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.conn_param_update_calls == 3UL);
    push_gap_disconnected(1U);
    ble_hid_poll_events();
    push_gap_connected(2U);
    ble_hid_poll_events();
    g_sd_mock.conn_param_update_calls = 0UL;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = UART_MSG_IDLE_MODE;
    cmd.idle_relaxed = true;
    ble_hid_handle_cmd(&cmd);
    assert(g_sd_mock.conn_param_update_calls == 1UL);
}

int main(void) {
    test_ble_hid_init_adv_and_led();
    test_ble_hid_gatt_characteristics_and_sd_err();
    test_ble_hid_pairing_security_and_reports();
    test_ble_hid_connection_isolation_sec_info_and_sys_attr();
    test_ble_hid_disconnect_adv_timeout_and_drop();
    test_ble_hid_report_hold_allowed_and_refused();
#if defined(ENABLE_RF24) && ENABLE_RF24
    test_ble_hid_rf24_switching_and_boot();
#endif
    test_uncovered_common_nrf51_symbols();
    test_ble_hid_round3_contracts();
    test_ble_name();
    test_radio_update();
    test_idle_mode();
#if defined(ENABLE_RF24) && ENABLE_RF24
    test_ble_hid_rf24_round3_contracts();
#endif
    printf("test_common_nrf51 (rf24=%d old=%d pulse=%d): PASS\n",
           ENABLE_RF24, RF24_RECEIVER_OLD, BOARD_WK_PULSE);
    return 0;
}
