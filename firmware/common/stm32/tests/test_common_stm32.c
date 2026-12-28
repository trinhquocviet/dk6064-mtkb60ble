#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "keyboard/keymap_internal.h"
#include "tusb.h"
#include "class/hid/hid_device.h"
#include "loader_core.h"

void tud_suspend_cb(bool remote_wakeup_en);
void tud_resume_cb(void);
void tud_hid_report_complete_cb(uint8_t instance, const uint8_t *report, uint16_t len);

void mock_boot_reset(void);
uint32_t mock_boot_uf2_count(void);
uint32_t mock_boot_app_reset_count(void);

static uint32_t s_tud_task_calls = 0UL;
static uint32_t s_tud_remote_wakeup_calls = 0UL;
static bool s_suspend_cb_called = false;
static bool s_suspend_cb_val = false;
static bool s_suspend_cb_rwu = false;
static uint8_t s_report_done_last_itf = 0xFFU;

bool tud_remote_wakeup(void) {
    s_tud_remote_wakeup_calls++;
    return true;
}

void tud_task(void) {
    s_tud_task_calls++;
}

static void on_test_suspend(bool suspended, bool rwu) {
    s_suspend_cb_called = true;
    s_suspend_cb_val = suspended;
    s_suspend_cb_rwu = rwu;
}

static void on_test_report_done(uint8_t itf) {
    s_report_done_last_itf = itf;
}

static void reset_env(bool vbus_high) {
    memset(&g_app, 0, sizeof(g_app));
    app_ctx_init();
    mock_boot_reset();
    s_tud_task_calls = 0UL;
    s_tud_remote_wakeup_calls = 0UL;

    clock_test_set_millis(1000UL);
    clock_test_set_usb_fail(false);
    gpio_test_reset();
    gpio_clocks_init();
    gpio_cfg(PIN_VBUS_DET, GPIO_MODE_IN, GPIO_PULL_DOWN, GPIO_SPEED_LOW, 0U);
    gpio_test_set_pin(PIN_VBUS_DET, vbus_high);

    rtc_lpm_test_reset();
    rtc_lpm_init();
    adc_batt_test_set_hw_raw(1527U, 1527U);
    adc_batt_init(&g_app.batt);
    adc_batt_sample_hw(&g_app.batt);

    flash_store_test_reset();
    flash_store_fill_defaults(&g_app.nv_def);
    flash_store_load(&g_app.nv, &g_app.nv_def);
    app_sync_ps_cfg_from_nv();

    matrix_init();
    matrix_debounce_init(&g_app.db);
    keymap_state_init(&g_app.km);
    led_init();
    wk_pin_init();
    uart_ble_test_reset();
    uart_ble_init(16000000UL);
    vial_hid_init();
    usb_hid_fifo_init();
    usb_hid_test_set_mounted(vbus_high);
    usb_hid_test_set_ready(true, true);
    usb_hid_test_set_boot_protocol(false);
    ble_bridge_test_reset_stats();
    ble_bridge_init(&g_app.ble);

    power_save_init(&g_app.pwr, &g_app.ps_cfg, vbus_high, millis(), &app_ps_ops);
    g_app.prev_vbus = vbus_high;
    g_app.last_loop_ms = millis();
    g_app.last_scan_ms = millis();
    g_app.last_matrix_act_ms = millis();
    g_app.last_batt_poll_ms = millis();
}

static void test_unlock_vial_at(uint32_t now_ms) {
    uint8_t rx[32];
    uint8_t tx[32];
    vial_telemetry_view_t view;
    vial_actions_t act;

    memset(&view, 0, sizeof(view));
    view.uptime_ms = now_ms;
    view.matrix_bits[UNLOCK_ROW_0] = (uint16_t)(1U << UNLOCK_COL_0);
    view.matrix_bits[UNLOCK_ROW_1] = (uint16_t)(1U << UNLOCK_COL_1);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x06U;
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    assert(!vial_hid_is_unlocked());

    rx[1] = 0x07U;
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    assert(tx[0] == 0U && !vial_hid_is_unlocked());

    clock_test_set_millis(now_ms + VIAL_UNLOCK_HOLD_MS);
    view.uptime_ms = millis();
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    assert(tx[0] == 1U && vial_hid_is_unlocked_at(millis()));
    assert(vial_hid_is_unlocked());
}

static void test_app_ctx_and_nv(void) {
    reset_env(true);
    assert(g_app.nv_min_delay_ms == 300UL);
    assert(g_app.last_ble_tx_pct == 0xFFU);

    g_app.nv.light_stop_ms = 0U;
    app_sync_ps_cfg_from_nv();
    assert(g_app.ps_cfg.light_stop_ms == 50U);

    g_app.nv.light_stop_ms = 120U;
    g_app.nv.deep_sleep_sec = 450U;
    g_app.nv.ble_wake_ms = 35U;
    app_sync_ps_cfg_from_nv();
    assert(g_app.ps_cfg.light_stop_ms == 120U);
    assert(g_app.ps_cfg.deep_sleep_sec == 450U);
    assert(g_app.ps_cfg.ble_wake_ms == 35U);
    assert(!g_app.ps_cfg.arm_uart_rx_wake);

    adc_batt_test_set_hw_raw(1527U, 1527U);
    adc_batt_sample_hw(&g_app.batt);
    assert(app_vbus_is_power_safe(false));
    adc_batt_test_set_hw_raw(1650U, 1527U);
    assert(app_vbus_is_power_safe(true));
    assert(!app_vbus_is_power_safe_fresh(false));
    assert(app_vbus_is_power_safe_fresh(true));

    app_mark_nv_dirty(1000UL, true);
    assert(g_app.nv_dirty && g_app.nv_min_delay_ms == 30UL);
    g_app.nv_dirty = false;
    g_app.nv_min_delay_ms = 300UL;

    app_mark_nv_dirty(1000UL, false);
    assert(g_app.nv_dirty && g_app.nv_min_delay_ms == 300UL);
    app_mark_nv_dirty(1100UL, true);
    assert(g_app.nv_dirty && g_app.nv_dirty_ms == 1000UL && g_app.nv_min_delay_ms == 30UL);
    app_mark_nv_dirty(1200UL, false);
    assert(g_app.nv_min_delay_ms == 30UL);

    assert(!app_service_nv_persistence(1020UL, true, true, false));
    assert(!app_service_nv_persistence(1050UL, true, false, false));
    {
        static const uint8_t zkeys[6] = { 0 };
        static const uint8_t znkro[KEYMAP_NKRO_BYTES] = { 0 };
        usb_hid_test_set_ready(false, true);
        usb_hid_queue_keyboard(false, 0U, zkeys, znkro);
        assert(usb_hid_tx_busy() && !uart_ble_tx_busy());
        assert(!app_service_nv_persistence(1050UL, true, true, false));
        usb_hid_test_set_ready(true, true);
        while (usb_hid_tx_busy()) {
            usb_hid_pump();
        }
    }
    assert(app_service_nv_persistence(1050UL, true, true, false));
    assert(!g_app.nv_dirty && flash_store_slot_count() == 1U);

    app_mark_nv_dirty(2000UL, false);
    assert(!app_service_nv_persistence(4999UL, true, false, false));
    assert(app_service_nv_persistence(5000UL, true, false, false));
    assert(!g_app.nv_dirty && flash_store_slot_count() == 2U);

    while (flash_store_slot_count() < NV_SLOT_COUNT) {
        assert(flash_store_save(&g_app.nv));
    }
    adc_batt_test_set_hw_raw(1700U, 1527U);
    app_mark_nv_dirty(6000UL, true);
    assert(!app_service_nv_persistence(6100UL, false, true, true));
    assert(g_app.nv_dirty && g_app.nv_save_retry_pending && g_app.nv_save_retry_at_ms == 11100UL);
    assert(!app_service_nv_persistence(11099UL, true, true, true));
    assert(app_service_nv_persistence(11100UL, true, true, true));
    assert(!g_app.nv_dirty && !g_app.nv_save_retry_pending);
    assert(flash_store_slot_count() == 1U);

    while (flash_store_slot_count() < (NV_SLOT_COUNT - 1U)) {
        assert(flash_store_save(&g_app.nv));
    }
    assert(!app_service_nv_persistence(12000UL, false, true, true));
    assert(g_app.nv_compact_retry_pending && g_app.nv_compact_retry_at_ms == 72000UL);
    assert(!app_service_nv_persistence(71999UL, true, true, true));
    assert(app_service_nv_persistence(72000UL, true, true, true));
    assert(!g_app.nv_compact_retry_pending && flash_store_slot_count() == 1U);

    {
        uint16_t slots_before = flash_store_slot_count();
        assert(!g_app.nv_dirty);
        app_flush_nv_before_reboot(true);
        assert(flash_store_slot_count() == slots_before);
    }

    g_app.nv.debounce_ms = 9U;
    app_mark_nv_dirty(73000UL, false);
    g_app.nv_save_retry_pending = true;
    app_flush_nv_before_reboot(false);
    assert(!g_app.nv_dirty && !g_app.nv_save_retry_pending && flash_store_slot_count() == 2U);

    g_app.nv.debounce_ms = 11U;
    clock_test_set_millis(74000UL);
    app_perform_factory_reset(false);
    assert(g_app.nv.debounce_ms == g_app.nv_def.debounce_ms);
    assert(g_app.nv_dirty && g_app.nv_save_retry_pending);

    app_perform_factory_reset(true);
    assert(!g_app.nv_dirty && !g_app.nv_save_retry_pending);
    assert(flash_store_slot_count() == 1U);
}

static void test_app_output_and_ble_cmds(void) {
    uint8_t rid = 0U;
    uint8_t len = 0U;
    uint8_t data[22];
    uint8_t tx[64];
    uint16_t n;
    keymap_output_t out;

    reset_env(true);
    memset(&out, 0, sizeof(out));
    out.mods = 0x02U;
    out.keys[0] = 0x04U;
    app_dispatch_keyboard_output(&out, millis());
    assert(usb_hid_test_take_shared(&rid, &len, data));
    assert(rid == USB_HID_REPORT_ID_6KRO && data[0] == 0x02U && data[2] == 0x04U);

    app_dispatch_keyboard_output(&out, millis());
    assert(!usb_hid_test_take_shared(&rid, &len, data));
    out.mods = 0x06U;
    app_dispatch_keyboard_output(&out, millis());
    assert(usb_hid_test_take_shared(&rid, &len, data));
    assert(rid == USB_HID_REPORT_ID_6KRO && data[0] == 0x06U && data[2] == 0x04U);

    out.nkro_active = true;
    out.nkro_bits[0] = 0x10U;
    out.consumer_usage = 0x00E9U;
    out.system_usage = 0x0082U;
    app_dispatch_keyboard_output(&out, millis());
    while (usb_hid_tx_busy()) {
        usb_hid_pump();
    }
    assert(usb_hid_test_take_shared(&rid, &len, data));
    assert(rid == USB_HID_REPORT_ID_6KRO && data[0] == 0U && data[2] == 0U);
    assert(usb_hid_test_take_shared(&rid, &len, data));
    assert(rid == USB_HID_REPORT_ID_NKRO && data[0] == 0x06U && data[1] == 0x10U);
    assert(usb_hid_test_take_shared(&rid, &len, data));
    assert(rid == USB_HID_REPORT_ID_CONS && data[0] == 0xE9U);
    assert(usb_hid_test_take_shared(&rid, &len, data));
    assert(rid == USB_HID_REPORT_ID_SYS && data[0] == 0x82U);

    app_dispatch_keyboard_output(&out, millis());
    assert(!usb_hid_test_take_shared(&rid, &len, data));
    out.nkro_bits[0] = 0x30U;
    app_dispatch_keyboard_output(&out, millis());
    assert(usb_hid_test_take_shared(&rid, &len, data));
    assert(rid == USB_HID_REPORT_ID_NKRO && data[1] == 0x30U);

    usb_hid_test_set_mounted(false);
    out.keys[0] = 0x05U;
    app_dispatch_keyboard_output(&out, millis());
    assert(!usb_hid_test_take_shared(&rid, &len, data));
    assert(g_app.usb_last_out.mods == 0U && g_app.usb_last_out.keys[0] == 0U);

    usb_hid_test_set_mounted(true);
#ifdef DEBUG_SYNTH_KEY
    g_app.synth_active = true;
    g_app.synth_mods = 0x01U;
    g_app.synth_kc = 0x06U;
    g_app.synth_end_ms = millis() + 100UL;
    memset(&out, 0, sizeof(out));
    app_dispatch_keyboard_output(&out, millis());
    assert(usb_hid_test_take_shared(&rid, &len, data));
    assert(rid == USB_HID_REPORT_ID_6KRO && data[0] == 0x01U && data[2] == 0x06U);
    clock_test_advance_ms(100UL);
    app_dispatch_keyboard_output(&out, millis());
    assert(!g_app.synth_active);
    assert(usb_hid_test_take_shared(&rid, &len, data));
    assert(rid == USB_HID_REPORT_ID_6KRO && data[0] == 0U && data[2] == 0U);
#endif

    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    app_send_ble_channel_key_cmd(0x07U);
    assert(g_app.pwr.override == TRANSPORT_FORCE_BLE && !g_app.pwr.active_is_usb);
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n >= 16U && tx[n - 11U] == 0xFDU && tx[n - 10U] == 0x07U && tx[n - 1U] == 0xFFU);
    assert(wk_pin_is_high());

    app_send_ble_channel_key_cmd(BLE_BRIDGE_CMD_RF24_MODE);
    assert(g_app.rf24_win.pending && !g_app.rf24_win.forced);
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 11U && tx[1] == BLE_BRIDGE_CMD_RF24_MODE);
    power_save_set_override(&g_app.pwr, &g_app.ps_cfg, TRANSPORT_FORCE_USB, &app_ps_ops);
    power_save_rf24_window_cancel(&g_app.rf24_win);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    app_send_ble_channel_key_cmd(BLE_BRIDGE_CMD_RF24_MODE);
    assert(g_app.rf24_win.pending && g_app.rf24_win.forced);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));

    memset(&out, 0, sizeof(out));
    out.mods = 0x04U;
    out.keys[0] = 0x07U;
    out.consumer_usage = 0x00EAU;
    out.system_usage = 0x0081U;
    app_dispatch_keyboard_output(&out, millis());
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 21U && tx[1] == 0x00U && tx[12] == 0x0BU && tx[17] == 0x0CU);

    app_dispatch_keyboard_output(&out, millis());
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
    out.keys[0] = 0x09U;
    app_dispatch_keyboard_output(&out, millis());
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 11U && tx[0] == 0xFDU && tx[1] == 0x00U && tx[4] == 0x09U && tx[10] == 0xFFU);

    ble_bridge_reconnect_begin(&g_app.ble, millis(), 1200U);
    out.keys[0] = 0x08U;
    app_dispatch_keyboard_output(&out, millis());
    assert(ble_bridge_queue_len(&g_app.ble) > 0U);
    ble_bridge_reconnect_cancel(&g_app.ble);
    assert(!ble_bridge_is_reconnecting(&g_app.ble));
}

static void test_app_actions_hid_and_ops(void) {
    uint8_t rx[32];
    uint8_t tx[32];
    uint8_t raw_out[32];
    uint8_t uart_tx[64];
    uint16_t n;

    reset_env(true);
    assert(!app_process_raw_hid_request(millis(), true));

    (void)uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    app_handle_keymap_action_event(QK_BOOT, millis(), true);
    assert(mock_boot_uf2_count() == 0UL && mock_boot_app_reset_count() == 0UL);
    assert(!g_app.nv_dirty && uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx)) == 0U);

    g_app.nv.debounce_ms = 12U;
    app_handle_keymap_action_event(QK_CLEAR_EEPROM, millis(), true);
    assert(g_app.nv.debounce_ms == 12U);

    app_handle_keymap_action_event(KC_USER_BATT_Q, millis(), true);
    assert(uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx)) == 0U);

    test_unlock_vial_at(millis());
    app_handle_keymap_action_event(QK_CLEAR_EEPROM, millis(), true);
    assert(g_app.nv.debounce_ms == g_app.nv_def.debounce_ms && !g_app.nv_dirty);

    app_handle_keymap_action_event(KC_USER_HOST_TOG, millis(), true);
    assert(g_app.nv.host_mode == (ENABLE_VIA ? NV_HOST_VIA : NV_HOST_VIAL) && !g_app.nv_dirty);
    g_app.nv_dirty = false;
    uint32_t prev_qsid21 = g_app.nv.qsid_21_magic;
    app_handle_keymap_action_event(KC_USER_NKRO_TOG, millis(), true);
    assert(g_app.nv.qsid_21_magic == (prev_qsid21 ^ 0x80UL));
    assert(g_app.nv_dirty && g_app.nv_min_delay_ms == 300UL);

    app_handle_keymap_action_event(KC_USER_BT_CH1, millis(), true);
    assert(!ble_bridge_rf24_mode(&g_app.ble) && g_app.pwr.override == TRANSPORT_FORCE_BLE);
    n = uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    assert(n >= 11U && uart_tx[n - 11U] == 0xFDU && uart_tx[n - 10U] == 0x07U && uart_tx[n - 1U] == 0xFFU);

    app_handle_keymap_action_event(KC_USER_BT_CH2, millis(), true);
    n = uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    assert(n >= 11U && uart_tx[n - 11U] == 0xFDU && uart_tx[n - 10U] == 0x08U && uart_tx[n - 1U] == 0xFFU);

    app_handle_keymap_action_event(KC_USER_BT_CH3, millis(), true);
    n = uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    assert(n >= 11U && uart_tx[n - 11U] == 0xFDU && uart_tx[n - 10U] == 0x09U && uart_tx[n - 1U] == 0xFFU);

    app_handle_keymap_action_event(KC_USER_BT_PAIR, millis(), true);
    n = uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    assert(n >= 11U && uart_tx[n - 11U] == 0xFDU && uart_tx[n - 10U] == 0x11U && uart_tx[n - 1U] == 0xFFU);

    app_handle_keymap_action_event(KC_USER_BT_UNPAIR, millis(), true);
    n = uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    assert(n >= 11U && uart_tx[n - 11U] == 0xFDU && uart_tx[n - 10U] == 0x04U && uart_tx[n - 1U] == 0xFFU);

    wk_pin_set(false);
    (void)uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    app_handle_keymap_action_event(KC_USER_BATT_Q, millis(), false);
    assert(uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx)) == 0U);
    wk_pin_set(true);
    (void)uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));

    app_handle_keymap_action_event(KC_USER_BATT_Q, millis(), false);
    assert(g_app.last_ble_tx_pct == g_app.batt.pct);
    n = uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    assert(n == 5U && uart_tx[0] == 0xFDU && uart_tx[1] == 0x0DU && uart_tx[4] == 0xFFU);
    {
        uint32_t t0 = millis();
        led_update(true, false, false, 0U, t0);
        assert(led_test_esc_on());
        led_update(true, false, false, 0U, t0 + 80UL);
        assert(!led_test_esc_on());
        led_update(true, false, false, 0U, t0 + 160UL);
        assert(led_test_esc_on());
        led_update(true, false, false, 0U, t0 + 240UL);
        assert(!led_test_esc_on());
        led_update(true, false, false, 0U, t0 + 320UL);
        assert(!led_test_esc_on());

        adc_batt_test_set_hw_raw(1700U, 1527U);
        adc_batt_sample_hw(&g_app.batt);
        adc_batt_sample_hw(&g_app.batt);
        adc_batt_sample_hw(&g_app.batt);
        assert(g_app.batt.pct <= BATT_PCT_LOW);
        t0 = millis() + 500UL;
        clock_test_set_millis(t0);
        app_handle_keymap_action_event(KC_USER_BATT_Q, t0, false);
        {
            uint32_t k;
            for (k = 0UL; k < 8UL; ++k) {
                led_update(true, false, false, 0U, t0 + (k * 80UL));
                assert(led_test_esc_on() == ((k & 1UL) == 0UL));
            }
            led_update(true, false, false, 0U, t0 + 640UL);
            assert(!led_test_esc_on());
        }
        adc_batt_test_set_hw_raw(1527U, 1527U);
        adc_batt_init(&g_app.batt);
        adc_batt_sample_hw(&g_app.batt);
        (void)uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    }

    app_handle_keymap_action_event(KC_USER_MODE_TOG, millis(), true);
    assert(g_app.pwr.override == TRANSPORT_AUTO && g_app.pwr.active_is_usb);

    g_app.led_test_active = true;
    led_set_raw(true, true);
    app_handle_keymap_action_event(KC_USER_SOFT_LOCK, millis(), true);
    assert(g_app.pwr.state == PWR_STATE_SOFT_LOCK);
    assert(!g_app.led_test_active && !led_test_esc_on() && !led_test_caps_on());
    assert(power_save_action_blocked(&g_app.pwr));
    assert(power_save_output_blocked(&g_app.pwr));
    app_handle_keymap_action_event(KC_USER_HOST_TOG, millis(), true);
    assert(g_app.nv.host_mode == (ENABLE_VIA ? NV_HOST_VIA : NV_HOST_VIAL));

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x07U;
    rx[2] = 2U;
    app_on_raw_rx(0);
    app_on_raw_rx(rx);
    assert(g_app.raw_rx_pending);
    rx[2] = 1U;
    app_on_raw_rx(rx);
    assert(g_app.raw_rx_buf[2] == 2U);
    assert(app_process_raw_hid_request(millis(), true));
    assert(!g_app.raw_rx_pending);
    assert(usb_hid_test_take_raw(raw_out) && raw_out[0] == 0xFDU && raw_out[3] == 2U);
    assert(g_app.pwr.state != PWR_STATE_SOFT_LOCK);
    led_update(true, false, false, 0U, millis());
    assert(led_test_esc_on());
    led_update(true, false, false, 0U, millis() + LED_ACTIVE_INDICATION_MS);
    assert(!led_test_esc_on());

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x03U;
    rx[1] = 0x05U;
    app_on_raw_rx(rx);
    assert(app_process_raw_hid_request(millis(), true));
    assert(usb_hid_test_take_raw(raw_out));
    {
        uint32_t t0 = millis();
        uint32_t k;
        for (k = 0UL; k < 6UL; ++k) {
            led_update(true, false, false, 0U, t0 + (k * 80UL));
            assert(led_test_esc_on() == ((k & 1UL) == 0UL));
        }
        led_update(true, false, false, 0U, t0 + 480UL);
        assert(!led_test_esc_on());
    }

    g_app.nv_dirty = false;
    memset(rx, 0, sizeof(rx));
    rx[0] = 0x03U;
    rx[1] = 0x02U;
    rx[4] = 0x00U;
    rx[5] = 0x01U;
    app_on_raw_rx(rx);
    assert(app_process_raw_hid_request(millis(), true));
    assert(g_app.nv_dirty && g_app.nv.layout_options == 0x0001U);
    assert(usb_hid_test_take_raw(raw_out));

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x0AU;
    rx[2] = 0x03U;
    rx[3] = 50U;
    rx[4] = 0U;
    app_on_raw_rx(rx);
    assert(app_process_raw_hid_request(millis(), true));
    assert(g_app.led_test_active && led_test_esc_on() && led_test_caps_on());
    assert(usb_hid_test_take_raw(raw_out));

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0xB1U;
    app_on_raw_rx(rx);
    assert(app_process_raw_hid_request(millis(), true));
    assert(g_app.boot_jump_pending && g_app.boot_jump_to_app && g_app.boot_jump_at_ms == millis() + 30UL);
    assert(usb_hid_test_take_raw(raw_out));

    app_on_usb_suspend(false, false);
    app_on_usb_report_done(0U);
    assert(g_app.usb_report_done_flag);

    gpio_test_set_pin(PIN_VBUS_DET, false);
    assert(!app_ops_read_vbus_debounced());
    gpio_test_set_pin(PIN_VBUS_DET, true);
    assert(app_ops_read_vbus_debounced());

    assert(app_ps_ops.set_usb_clock(false));
    app_ps_ops.usb_remote_wakeup();
    assert(s_tud_remote_wakeup_calls == 1UL);
    while (usb_hid_tx_busy()) {
        usb_hid_pump();
    }
    while (usb_hid_test_take_shared(&rx[0], &rx[1], tx)) {
    }
    g_app.nv.qsid_21_magic &= ~0x80UL;
    app_ps_ops.send_all_keys_up(true);
    assert(usb_hid_test_take_shared(&rx[0], &rx[1], tx) && rx[0] == USB_HID_REPORT_ID_6KRO && tx[0] == 0U);
    while (usb_hid_tx_busy()) {
        usb_hid_pump();
    }
    while (usb_hid_test_take_shared(&rx[0], &rx[1], tx)) {
    }
    g_app.nv.qsid_21_magic |= 0x80UL;
    app_ps_ops.send_all_keys_up(true);
    assert(usb_hid_test_take_shared(&rx[0], &rx[1], tx) && rx[0] == USB_HID_REPORT_ID_NKRO && tx[0] == 0U);
    while (usb_hid_tx_busy()) {
        usb_hid_pump();
    }
    while (usb_hid_test_take_shared(&rx[0], &rx[1], tx)) {
    }
    {
        uint16_t mat[MATRIX_ROWS] = { 0 };
        keymap_output_t kout;
        mat[0] = 0x0002U;
        keymap_process_matrix(&g_app.nv, mat, millis(), &g_app.km, &kout);
        assert(g_app.km.latched_kc[0][1] != 0U);
    }
    app_ps_ops.flush_outgoing_reports(true);
    assert(g_app.km.latched_kc[0][1] == 0U);
    assert(usb_hid_test_take_shared(&rx[0], &rx[1], tx));

    g_app.pwr.active_is_usb = false;
    ble_bridge_set_rf24_mode(&g_app.ble, true);
    app_ps_ops.on_ble_reconnect_start();
    assert(!ble_bridge_is_reconnecting(&g_app.ble));
    ble_bridge_set_rf24_mode(&g_app.ble, false);
    {
        keymap_output_t bout;
        memset(&bout, 0, sizeof(bout));
        bout.keys[0] = 0x04U;
        (void)uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
        app_dispatch_keyboard_output(&bout, millis());
        assert(uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx)) > 0U);
        app_dispatch_keyboard_output(&bout, millis());
        assert(uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx)) == 0U);
        app_ps_ops.on_ble_reconnect_start();
        assert(ble_bridge_is_reconnecting(&g_app.ble));
        power_save_set_ble_reconnecting(&g_app.pwr, true);
        assert(g_app.pwr.ble_reconnecting);
        app_ps_ops.flush_outgoing_reports(false);
        assert(!ble_bridge_is_reconnecting(&g_app.ble) && !g_app.pwr.ble_reconnecting);
        (void)uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
        app_dispatch_keyboard_output(&bout, millis());
        assert(uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx)) > 0U);
    }

    led_set_raw(true, true);
    assert(led_test_esc_on() && led_test_caps_on());
    (void)app_ps_ops.stop_ms(20U, false, 0x1FU, 0x7FFFU);
    assert(!led_test_esc_on() && !led_test_caps_on());
    led_set_raw(true, false);
    (void)app_ps_ops.stop_masked(true, 10U, false, false, 0x1FU, 0x7FFFU);
    assert(!led_test_esc_on());
    led_set_raw(true, true);
    (void)app_ps_ops.stop_usb_suspend();
    assert(!led_test_esc_on() && !led_test_caps_on());
}

static bool raw_name_cmd(uint8_t op, uint8_t len, const char *text, uint8_t out[32]) {
    uint8_t rx[32];

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x12U;
    rx[2] = op;
    rx[3] = len;
    memcpy(&rx[4], text, strlen(text));
    app_on_raw_rx(rx);
    assert(app_process_raw_hid_request(millis(), true));
    assert(usb_hid_test_take_raw(out));
    return out[0] == 0xFDU;
}

static void test_ble_name_bridge(void) {
    uint8_t out[32];
    uint8_t tx[64];
    uint8_t reply[19];
    uint32_t sleeps;
    uint16_t n;
    uint16_t i;
    ble_rx_event_t ev;

    reset_env(true);
    assert(raw_name_cmd(0xFFU, 0U, "", out) && out[3] == 0U);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(!raw_name_cmd(1U, 4U, "Desk", out));
    assert(!raw_name_cmd(2U, 0U, "", out));
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    sleeps = uart_ble_test_sleep_edge_count();
    assert(raw_name_cmd(0U, 0U, "", out));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    for (i = 0U; i < n && tx[i] != 0xFDU; ++i) {
    }
    assert(i + 20U <= n && tx[i + 1U] == 0x13U && tx[i + 2U] == 0U && tx[i + 3U] == 0U && tx[i + 19U] == 0xFFU);
    assert(uart_ble_test_sleep_edge_count() == sleeps + 1UL && !wk_pin_is_high());

    test_unlock_vial_at(millis());
    assert(!raw_name_cmd(1U, 17U, "Desk", out));
    assert(!raw_name_cmd(1U, 2U, "a\x0E", out));
    assert(!raw_name_cmd(1U, 2U, "a\xF5", out));
    assert(!raw_name_cmd(1U, 2U, "a\x7F", out));
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
    assert(raw_name_cmd(1U, 4U, "Desk", out));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    for (i = 0U; i < n && tx[i] != 0xFDU; ++i) {
    }
    assert(i + 20U <= n && tx[i + 2U] == 1U && memcmp(&tx[i + 3U], "Desk\0\0\0\0\0\0\0\0\0\0\0\0", 16U) == 0);
    assert(raw_name_cmd(0xFFU, 0U, "", out) && out[3] == 0U);

    memset(reply, 0, sizeof(reply));
    reply[0] = 0xFDU;
    reply[1] = 0x04U;
    memcpy(&reply[2], "Desk", 4U);
    uart_ble_test_inject_rx(reply, (uint16_t)sizeof(reply));
    (void)ble_bridge_poll_rx(&g_app.ble, &ev);
    assert(raw_name_cmd(0xFFU, 0U, "", out) && out[3] == 0U);
    reply[18] = 0xFFU;
    uart_ble_test_inject_rx(reply, 7U);
    assert(!ble_bridge_poll_rx(&g_app.ble, &ev));
    uart_ble_test_inject_rx(&reply[7], 12U);
    assert(ble_bridge_poll_rx(&g_app.ble, &ev) && !ev.ble_status_hint);
    assert(raw_name_cmd(0xFFU, 0U, "", out) && out[3] == 1U && memcmp(&out[4], "Desk\0", 5U) == 0);
    reply[0] = 0xFDU;
    reply[1] = 0x01U;
    reply[2] = 0x01U;
    reply[3] = 0xFFU;
    uart_ble_test_inject_rx(reply, 4U);
    assert(ble_bridge_poll_rx(&g_app.ble, &ev) && ev.caps_on);
}

static uint32_t s_radio_flash[0x21000U / 4U];
static loader_t s_radio;

static void radio_send(const uint8_t *data, uint8_t len) {
    uart_ble_test_inject_rx(data, len);
}

static void radio_erase(uint32_t addr) {
    memset((uint8_t *)s_radio_flash + (addr - RADIO_LOADER_BASE), 0xFF, RADIO_FLASH_PAGE);
}

static void radio_write(uint32_t addr, const uint32_t *src, uint32_t words) {
    memcpy((uint8_t *)s_radio_flash + (addr - RADIO_LOADER_BASE), src, words * 4UL);
}

static const uint8_t *radio_flash(uint32_t addr) {
    return (const uint8_t *)s_radio_flash + (addr - RADIO_LOADER_BASE);
}

static const loader_ops_t s_radio_ops = { radio_send, radio_erase, radio_write, radio_flash };

static void radio_serve(void) {
    uint8_t tx[512];
    uint16_t n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    uint16_t i;

    for (i = 0U; i < n; ++i) {
        (void)loader_feed(&s_radio, tx[i]);
    }
}

static bool raw_radio(uint8_t op, uint8_t type, const void *payload, uint8_t len, uint8_t out[32]) {
    uint8_t rx[32];

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x13U;
    rx[2] = op;
    rx[3] = type;
    rx[4] = len;
    memcpy(&rx[5], payload, (len <= 26U) ? len : 26U);
    app_on_raw_rx(rx);
    assert(app_process_raw_hid_request(millis(), true));
    assert(usb_hid_test_take_raw(out));
    return out[0] == 0xFDU;
}

static uint8_t radio_ask(uint8_t type, const void *payload, uint8_t len) {
    uint8_t out[32];

    assert(raw_radio(VIAL_RADIO_SEND, type, payload, len, out));
    radio_serve();
    assert(app_radio_poll(millis(), true));
    assert(raw_radio(VIAL_RADIO_POLL, 0U, "", 0U, out));
    assert(out[3] == RADIO_LINK_OPEN && out[4] == type && out[5] > 0U);
    return out[6];
}

static void test_radio_link(void) {
    static const uint8_t info[8] = { 0xFDU, 0x05U, 9U, 2U, 3U, 4U, 1U, 0xFFU };
    static const uint8_t zkeys[6] = { 0 };
    uint32_t app[240];
    radio_image_header_t head;
    uint8_t out[32];
    uint8_t tx[128];
    uint16_t n;
    uint32_t off;
    ble_rx_event_t ev;

    reset_env(true);
    memset(s_radio_flash, 0xFF, sizeof(s_radio_flash));
    loader_init(&s_radio, &s_radio_ops, 9U);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(!raw_radio(VIAL_RADIO_OPEN, 0U, "", 0U, out) && !raw_radio(VIAL_RADIO_CONFIRM, 0U, "", 0U, out));
    assert(!raw_radio(VIAL_RADIO_SEND, 2U, "", 0U, out) && !raw_radio(0x05U, 0U, "", 0U, out));
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    assert(raw_radio(VIAL_RADIO_INFO, 0U, "", 0U, out));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n >= 5U && memchr(tx, 0x14, n) != 0);
    assert(raw_radio(VIAL_RADIO_POLL, 0U, "", 0U, out) && out[3] == RADIO_LINK_OFF && out[22] == 0U);
    uart_ble_test_inject_rx(info, (uint16_t)sizeof(info));
    assert(ble_bridge_poll_rx(&g_app.ble, &ev) && !ev.ble_status_hint && !ev.caps_changed);
    assert(raw_radio(VIAL_RADIO_POLL, 0U, "", 0U, out) && out[22] == 1U && memcmp(&out[23], &info[2], 5U) == 0);

    test_unlock_vial_at(millis());
    assert(!raw_radio(VIAL_RADIO_SEND, 2U, "", 0U, out));
    assert(raw_radio(VIAL_RADIO_OPEN, 0U, "", 0U, out));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n >= 5U && memcmp(&tx[n - 5U], "\xFD\x14\x01\xA4\xFF", 5U) == 0);
    assert(radio_link_active(&g_app.radio) && wk_pin_is_high());
    assert(!ble_bridge_send_keyboard(0U, zkeys) && !ble_bridge_send_battery(50U));
    clock_test_set_millis(millis() + RADIO_LINK_HELLO_MS);
    assert(app_radio_poll(millis(), true));
    radio_serve();
    assert(s_radio.greeted && app_radio_poll(millis(), true));
    assert(raw_radio(VIAL_RADIO_POLL, 0U, "", 0U, out));
    assert(out[3] == RADIO_LINK_OPEN && out[4] == RADIO_LINK_MSG_HELLO && out[5] == 7U && out[8] == 9U);
    clock_test_set_millis(millis() + 100UL);
    assert(app_radio_poll(millis(), true) && uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    memset(app, 0xFB, sizeof(app));
    app[0] = 0x20004000UL;
    app[1] = RADIO_APP_BASE + 0xC1UL;
    head = (radio_image_header_t){ RADIO_IMAGE_MAGIC, 9U, { 2U, 5U, 0U }, sizeof(app), loader_crc32((const uint8_t *)app, sizeof(app)), 0UL };
    head.header_crc32 = loader_crc32((const uint8_t *)&head, 16U);
    assert(radio_ask(LOADER_MSG_BEGIN, &head, sizeof(head)) == LOADER_OK);
    for (off = 0UL; off < sizeof(app); off += 24UL) {
        uint8_t p[26];

        p[0] = (uint8_t)(off / 4UL);
        p[1] = 0U;
        memcpy(&p[2], (const uint8_t *)app + off, 24U);
        assert(radio_ask(LOADER_MSG_DATA, p, sizeof(p)) == LOADER_OK);
    }
    assert(radio_ask(LOADER_MSG_END, "", 0U) == LOADER_OK && loader_can_boot(&s_radio));
    assert(!raw_radio(VIAL_RADIO_SEND, LOADER_MSG_BOOT, app, 27U, out));
    assert(radio_ask(LOADER_MSG_BOOT, "", 0U) == LOADER_OK && s_radio.boot_requested);

    uart_ble_test_inject_rx((const uint8_t *)"\xFB\x01\x85\x00\x00\x00\xFB\x40", 8U);
    assert(app_radio_poll(millis(), true) && g_app.radio.answer_type == LOADER_MSG_BOOT);
    assert(!radio_link_send(&g_app.radio, LOADER_MSG_HELLO, zkeys, 4U));
    assert(!radio_link_send(&g_app.radio, RADIO_LINK_MSG_LAST + 1U, zkeys, 0U));
    assert(raw_radio(VIAL_RADIO_CLOSE, 0U, "", 0U, out));
    assert(!radio_link_active(&g_app.radio) && !wk_pin_is_high() && ble_bridge_send_battery(50U));

    assert(raw_radio(VIAL_RADIO_OPEN, 0U, "", 0U, out) && raw_radio(VIAL_RADIO_OPEN, 0U, "", 0U, out));
    assert(radio_link_active(&g_app.radio));
    clock_test_set_millis(millis() + RADIO_LINK_HOST_TIMEOUT_MS);
    assert(!app_radio_poll(millis(), true) && !radio_link_active(&g_app.radio) && ble_bridge_send_battery(50U));
    assert(raw_radio(VIAL_RADIO_OPEN, 0U, "", 0U, out));
    assert(!app_radio_poll(millis(), false) && !radio_link_active(&g_app.radio));
}

static void test_remaining_common_stm32_symbols(void) {
    const uint8_t *desc_ptr = 0;
    uint16_t desc_len;
    uint8_t rx_buf[16];
    mtkb60ble_nv_config_t nv;
    uint32_t t0;
    uint8_t tx_buf[32];
    uint16_t mat[MATRIX_ROWS];

    reset_env(true);
    t0 = millis();
    clock_advance_millis(42UL);
    assert(millis() == t0 + 42UL);
    delay_us(150UL);
    assert(millis() == t0 + 42UL);

    gpio_write(PIN_LED_ESC, false);
    assert(!gpio_test_get_out(PIN_LED_ESC));
    gpio_write(PIN_LED_ESC, true);
    assert(gpio_test_get_out(PIN_LED_ESC));

    uart_ble_set_pclk(48000000UL);
    assert(uart_ble_test_get_pclk() == 48000000UL);
    (void)uart_ble_test_take_tx(tx_buf, (uint16_t)sizeof(tx_buf));
    uart_ble_request_wake();

    s_suspend_cb_called = false;
    s_report_done_last_itf = 0xFFU;
    usb_desc_set_suspend_cb(on_test_suspend);
    usb_desc_set_report_complete_cb(on_test_report_done);
    tud_suspend_cb(true);
    assert(s_suspend_cb_called && s_suspend_cb_val && s_suspend_cb_rwu);
    tud_resume_cb();
    assert(!s_suspend_cb_val);
    tud_hid_report_complete_cb(USB_ITF_RAW_HID, rx_buf, 32U);
    assert(s_report_done_last_itf == USB_ITF_RAW_HID);
    desc_len = usb_desc_get_raw_report_desc(&desc_ptr);
    assert(desc_ptr != 0 && desc_len > 0U);
    usb_desc_clear_host_state();
    assert(!usb_desc_is_suspended() && !usb_desc_caps_led_on());

    test_unlock_vial_at(millis());
    vial_hid_force_lock();
    assert(!vial_hid_is_unlocked());

    assert(ble_bridge_send_query());
    assert(uart_ble_test_wake_count() >= 1UL);
    assert(uart_ble_test_take_tx(tx_buf, (uint16_t)sizeof(tx_buf)) == 6U);
    assert(tx_buf[0] == UART_BLE_WAKE_BYTE && tx_buf[1] == 0xFDU && tx_buf[2] == 0x10U && tx_buf[5] == 0xFFU);

    memset(mat, 0, sizeof(mat));
    assert(!matrix_any_debounced(&g_app.db));
    mat[0] = 0x0002U;
    assert(matrix_debounce_step(mat, millis(), 5U, true, &g_app.db));
    assert(matrix_any_debounced(&g_app.db));

    flash_store_fill_defaults(&nv);
    assert(flash_store_crc32((const uint32_t *)(const void *)&nv, (uint32_t)(offsetof(mtkb60ble_nv_config_t, crc32) / 4U)) == nv.crc32);
    assert(keymap_resolve_key(&nv, 0x01U, 0U, 1U) == KC_A);
    assert(keymap_resolve_key(&nv, 0x03U, 1U, 12U) == QK_BOOT);
    assert(keymap_resolve_key(&nv, 0x03U, 0U, 1U) == KC_A);

    {
        uint32_t stops_before = rtc_lpm_test_get_stop_calls();
        (void)lpm_enter_stop_masked(true, 5U, false, 0x1FU, 0x7FFFU);
        assert(rtc_lpm_test_get_stop_calls() == stops_before + 1UL);
    }

    assert(PIN_PORT(PA(5U)) == PIN_PORT_A && PIN_NUM(PA(5U)) == 5U);
    assert(PIN_PORT(PB(14U)) == PIN_PORT_B && PIN_NUM(PB(14U)) == 14U);
    assert(PIN_PORT(PC(10U)) == PIN_PORT_C && PIN_NUM(PC(10U)) == 10U);
    assert(PIN_PORT(PD(2U)) == PIN_PORT_D && PIN_NUM(PD(2U)) == 2U);
    assert(PIN_PORT(PH(1U)) == PIN_PORT_H && PIN_NUM(PH(1U)) == 1U);
    assert(VREFINT_CAL_ADDR == 0x1FFF7A2AUL && VIAL_PROTOCOL_VER == 6UL);
    assert(VIA_PROTO_VIAL_MODE == 0x0009U && VIA_PROTO_VIA_MODE == 0x000DU);
    assert(USB_BCD_DEVICE == (0x9000U | (FW_VERSION_MAJOR << 8U) | (FW_VERSION_MINOR << 4U) | FW_VERSION_PATCH));
    assert(FW_VERSION_U32 == ((FW_VERSION_MAJOR << 16U) | (FW_VERSION_MINOR << 8U) | FW_VERSION_PATCH));

    app_ops_send_battery();
    assert(g_app.last_ble_tx_pct == g_app.batt.pct);
    app_ops_flush_outgoing_reports(true);
    (void)uart_ble_test_take_tx(tx_buf, (uint16_t)sizeof(tx_buf));
    {
        uint32_t edges_before = uart_ble_test_sleep_edge_count();
        uint16_t n;
        app_send_ble_cmd_waking(0x08U);
        assert(!wk_pin_is_high());
        assert(uart_ble_test_sleep_edge_count() == edges_before + 1UL);
        n = uart_ble_test_take_tx(tx_buf, (uint16_t)sizeof(tx_buf));
#if BOARD_WK_PULSE
        {
            static const uint8_t sleep_frame[5] = { 0xFDU, 0x12U, 0x5AU, 0xA5U, 0xFFU };
            uint16_t cmd_off = (n >= 17U && tx_buf[n - 6U] == UART_BLE_WAKE_BYTE) ? 17U : 16U;
            assert(n >= cmd_off);
            assert(tx_buf[n - cmd_off] == 0xFDU && tx_buf[n - cmd_off + 1U] == 0x08U && tx_buf[n - cmd_off + 10U] == 0xFFU);
            assert(memcmp(&tx_buf[n - sizeof(sleep_frame)], sleep_frame, sizeof(sleep_frame)) == 0);
        }
#else
        assert(n >= 11U && tx_buf[n - 11U] == 0xFDU && tx_buf[n - 10U] == 0x08U && tx_buf[n - 1U] == 0xFFU);
#endif
        wk_pin_set(true);
#if BOARD_WK_PULSE
        assert(wk_pin_is_high() && !gpio_test_get_out(PIN_WK_PIN));
#else
        assert(wk_pin_is_high() && gpio_test_get_out(PIN_WK_PIN));
#endif
        edges_before = uart_ble_test_sleep_edge_count();
        (void)uart_ble_test_take_tx(tx_buf, (uint16_t)sizeof(tx_buf));
        app_send_ble_cmd_waking(0x09U);
        assert(wk_pin_is_high() && uart_ble_test_sleep_edge_count() == edges_before);
        assert(!uart_ble_tx_busy());
        wk_pin_set(false);
        assert(!wk_pin_is_high() && !gpio_test_get_out(PIN_WK_PIN));

        g_app.pwr.active_is_usb = false;
        g_app.pwr.wk_pin_high = true;
        edges_before = uart_ble_test_sleep_edge_count();
        app_send_ble_cmd_waking(0x07U);
        assert(wk_pin_is_high() && uart_ble_test_sleep_edge_count() == edges_before);
        g_app.pwr.active_is_usb = true;
        g_app.pwr.wk_pin_high = false;
        wk_pin_set(false);
    }
    app_enter_soft_lock_clean();
    assert(g_app.pwr.state == PWR_STATE_SOFT_LOCK);
}

static void test_keymap_codes_macro_and_ops(void) {
    static const uint8_t cons_qmk[] = {
        0xA8U, 0xA9U, 0xAAU, 0xABU, 0xACU, 0xADU, 0xAEU, 0xAFU, 0xB0U, 0xB1U,
        0xB2U, 0xB3U, 0xB4U, 0xB5U, 0xB6U, 0xB7U, 0xB8U, 0xB9U, 0xBAU, 0xBBU,
        0xBCU, 0xBDU, 0xBEU, 0xC1U, 0xC2U
    };
    static const char shifted_ascii[] = "!@#$%^&*()_+{}|:\"~<>?";
    uint8_t kc = 0U;
    uint8_t mods = 0U;
    size_t i;
    uint32_t batt_before;
    uint8_t tx[64];
    keymap_state_t km;
    keymap_output_t out;
    mtkb60ble_nv_config_t nv;

    for (i = 0U; i < sizeof(cons_qmk); ++i) {
        assert(km_consumer_qmk_to_hid(cons_qmk[i]) != 0U);
    }
    assert(km_consumer_qmk_to_hid(0xFFU) == 0U);
    assert(km_system_qmk_to_hid(0xA5U) == 0x0081U);
    assert(km_system_qmk_to_hid(0xA6U) == 0x0082U);
    assert(km_system_qmk_to_hid(0xA7U) == 0x0083U);
    assert(km_system_qmk_to_hid(0x00U) == 0U);

    assert(km_mod5_to_hid_mask(0x13U) == 0x30U);
    assert(km_qk_mods_hid_mask(0x02E0U) == 0x03U);

    for (i = 0U; shifted_ascii[i] != '\0'; ++i) {
        assert(km_ascii_to_hid((uint8_t)shifted_ascii[i], &kc, &mods));
        assert(kc != 0U && mods == 0x02U);
    }
    assert(km_ascii_to_hid((uint8_t)'z', &kc, &mods) && kc == 0x1DU && mods == 0U);
    assert(km_ascii_to_hid((uint8_t)'Z', &kc, &mods) && kc == 0x1DU && mods == 0x02U);
    assert(km_ascii_to_hid((uint8_t)'5', &kc, &mods) && kc == 0x22U && mods == 0U);
    assert(km_ascii_to_hid((uint8_t)'0', &kc, &mods) && kc == 0x27U && mods == 0U);
    assert(km_ascii_to_hid((uint8_t)'\n', &kc, &mods) && kc == 0x28U && mods == 0U);
    assert(km_ascii_to_hid(0xFFU, &kc, &mods) == false && kc == 0U && mods == 0U);

    flash_store_fill_defaults(&nv);
    memset(nv.macro_buf, 0, sizeof(nv.macro_buf));
    nv.macro_buf[0] = 'a';
    nv.macro_buf[1] = 0x00U;
    nv.macro_buf[2] = 0x01U;
    nv.macro_buf[3] = 0x02U;
    nv.macro_buf[4] = 0xE0U;
    nv.macro_buf[5] = 0x01U;
    nv.macro_buf[6] = 0x01U;
    nv.macro_buf[7] = 0x04U;
    nv.macro_buf[8] = 0x01U;
    nv.macro_buf[9] = 0x04U;
    nv.macro_buf[10] = 11U;
    nv.macro_buf[11] = 1U;
    nv.macro_buf[12] = 0x01U;
    nv.macro_buf[13] = 0x05U;
    nv.macro_buf[14] = 0x04U;
    nv.macro_buf[15] = 0x02U;
    nv.macro_buf[16] = 0x01U;
    nv.macro_buf[17] = 0x06U;
    nv.macro_buf[18] = 0xE2U;
    nv.macro_buf[19] = 0xFFU;
    nv.macro_buf[20] = 0x01U;
    nv.macro_buf[21] = 0x07U;
    nv.macro_buf[22] = 0xE2U;
    nv.macro_buf[23] = 0xFFU;
    nv.macro_buf[24] = 0x01U;
    nv.macro_buf[25] = 0x03U;
    nv.macro_buf[26] = 0xE0U;
    nv.macro_buf[27] = 0x00U;

    keymap_state_init(&km);
    memset(&out, 0, sizeof(out));
    km_macro_start(&nv, &km, 1U);
    assert(km.macro_active);
    km_macro_advance(&nv, 100UL, &km, &out);
    assert(km.macro_releasing_tap && km.macro_tap_kc == 0x04U);
    km_macro_advance(&nv, 100UL + KEYMAP_TAP_HOLD_MS - 1UL, &km, &out);
    assert(km.macro_releasing_tap);
    km_macro_advance(&nv, 100UL + KEYMAP_TAP_HOLD_MS, &km, &out);
    assert(km.macro_waiting_delay);
    km_macro_advance(&nv, 100UL + KEYMAP_TAP_HOLD_MS + 10UL, &km, &out);
    assert(km.macro_releasing_tap && km.macro_tap_kc == 0x0204U && km.macro_tap_mods == 0x02U);
    km_macro_advance(&nv, 200UL, &km, &out);
    assert(km.macro_active);
    km_macro_advance(&nv, 210UL, &km, &out);
    assert(!km.macro_active);

    nv.macro_buf[0] = 0x01U;
    nv.macro_buf[1] = 0x7FU;
    km_macro_start(&nv, &km, 0U);
    km_macro_advance(&nv, 300UL, &km, &out);
    assert(!km.macro_active);
    km_macro_start(&nv, &km, NV_MACRO_COUNT);
    assert(!km.macro_active);

    reset_env(true);
    adc_batt_configure_coulomb(&g_app.batt, 500U, 2500U, 30U, 5U, 50U, BATT_LOW_MV_DEFAULT, BATT_CRIT_MV_DEFAULT);
    batt_before = (uint32_t)g_app.batt.used_uams;
    app_ps_ops.accumulate_coulomb(BATT_TIER_ACTIVE, 1000UL);
    assert(g_app.batt.used_uams > batt_before);
    assert(!app_ps_ops.check_unlock_combo(0U));
    gpio_test_set_pin(PIN_COL_7, false);
    assert(app_ps_ops.check_unlock_combo(1U));
    gpio_test_set_pin(PIN_COL_7, true);

    test_unlock_vial_at(millis());
    app_ps_ops.usb_stop();
    assert(!vial_hid_is_unlocked());
    app_ps_ops.usb_start();
    usb_hid_test_set_mounted(true);

    app_handle_keymap_action_event(QK_BOOT, millis(), true);
    app_handle_keymap_action_event(KC_USER_BT_CH2, millis(), true);
    app_handle_keymap_action_event(KC_USER_BT_CH3, millis(), true);
    app_handle_keymap_action_event(KC_USER_BT_PAIR, millis(), true);
    app_handle_keymap_action_event(KC_USER_BT_UNPAIR, millis(), true);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));

    g_app.nv.host_mode = ENABLE_VIA ? NV_HOST_VIAL : NV_HOST_VIA;
    app_handle_keymap_action_event(QK_CLEAR_EEPROM, millis(), true);
    assert(g_app.nv.host_mode == (ENABLE_VIA ? NV_HOST_VIAL : NV_HOST_VIA));
    test_unlock_vial_at(millis());
    app_handle_keymap_action_event(QK_CLEAR_EEPROM, millis(), true);
    assert(g_app.nv.host_mode == (ENABLE_VIA ? NV_HOST_VIA : NV_HOST_VIAL));

    {
        uint8_t crx[32];
        uint8_t ctx[32];
        vial_telemetry_view_t cview;
        vial_actions_t cact;

        memset(&cview, 0, sizeof(cview));
        cview.uptime_ms = millis();
        cview.matrix_bits[0] = 0x1234U;
        cview.matrix_bits[1] = 0x5678U;

        memset(crx, 0, sizeof(crx));
        crx[0] = 0x01U;
        vial_hid_process_packet(crx, ctx, &g_app.nv, &g_app.pwr, &cview, &cact);
        assert(ctx[1] == 0x00U && ctx[2] == (ENABLE_VIA ? 0x0DU : 0x09U));

        memset(crx, 0, sizeof(crx));
        crx[0] = 0xFDU;
        crx[1] = 0x11U;
        crx[2] = 0xFFU;
        vial_hid_process_packet(crx, ctx, &g_app.nv, &g_app.pwr, &cview, &cact);
        assert(ctx[0] == 0xFDU && ctx[2] == 0x00U && ctx[3] == (ENABLE_VIA ? NV_HOST_VIA : NV_HOST_VIAL));

        crx[2] = ENABLE_VIA ? NV_HOST_VIAL : NV_HOST_VIA;
        vial_hid_process_packet(crx, ctx, &g_app.nv, &g_app.pwr, &cview, &cact);
        assert(ctx[0] == 0xFFU);

        memset(crx, 0, sizeof(crx));
        crx[0] = 0x02U;
        crx[1] = 0x03U;
        crx[2] = 1U;
        vial_hid_process_packet(crx, ctx, &g_app.nv, &g_app.pwr, &cview, &cact);
#if ENABLE_VIA
        assert(ctx[0] == 0x02U && ctx[3] == 0x56U && ctx[4] == 0x78U);
#else
        assert(ctx[0] == 0x02U && ctx[2] == 0x12U && ctx[3] == 0x34U && ctx[4] == 0x56U && ctx[5] == 0x78U);
#endif

        memset(crx, 0, sizeof(crx));
        crx[0] = 0xFEU;
        crx[1] = 0x00U;
        vial_hid_process_packet(crx, ctx, &g_app.nv, &g_app.pwr, &cview, &cact);
#if ENABLE_VIAL
        assert(ctx[0] == (uint8_t)VIAL_PROTOCOL_VER && ctx[1] == 0U && ctx[2] == 0U && ctx[3] == 0U);
#else
        assert(ctx[0] == 0xFFU && ctx[1] == 0xFFU && ctx[2] == 0xFFU && ctx[3] == 0xFFU);
#endif
    }

    {
        uint32_t m0 = millis();
        clock_systick_enable(true);
        SysTick_Handler();
        assert(millis() == m0 + 1UL);
        clock_systick_enable(false);
        USART1_IRQHandler();
        assert(!usb_desc_boot_protocol());
        assert(!usb_hid_tx_busy());
    }

    {
        uint16_t mat[MATRIX_ROWS];

        flash_store_fill_defaults(&nv);
        nv.combos[0].keys[0] = KC_A;
        nv.combos[0].keys[1] = 0x0005U;
        nv.combos[0].output = 0x001DU;
        nv.tap_dances[0].on_tap = 0x0006U;
        nv.tap_dances[0].on_hold = 0x0007U;
        nv.tap_dances[0].tapping_term = 200U;
        nv.key_overrides[0].trigger_mods = 0x02U;
        nv.key_overrides[0].layers = 0x01U;
        nv.key_overrides[0].trigger = 0x0008U;
        nv.key_overrides[0].replacement = 0x0009U;
        nv.key_overrides[0].suppressed_mods = 0x02U;
        nv.key_overrides[0].options = 0x80U;
        nv.keymap[0][0][1] = KC_A;
        nv.keymap[0][0][2] = 0x0005U;
        nv.keymap[0][0][3] = QK_TAP_DANCE_MIN;
        nv.keymap[0][0][4] = KC_LSHIFT;
        nv.keymap[0][0][5] = 0x0008U;

        keymap_state_init(&km);
        memset(mat, 0, sizeof(mat));
        mat[0] = (uint16_t)((1U << 1U) | (1U << 2U));
        keymap_process_matrix(&nv, mat, 100UL, &km, &out);
#if ENABLE_VIAL
        keymap_process_matrix(&nv, mat, 100UL + nv.qsid_02_combo_term_ms + 5UL, &km, &out);
        assert(out.keys[0] == 0x1DU);
#else
        assert(out.keys[0] == KC_A && out.keys[1] == 0x0005U);
#endif

        memset(mat, 0, sizeof(mat));
        keymap_process_matrix(&nv, mat, 250UL, &km, &out);
        mat[0] = (uint16_t)(1U << 3U);
        keymap_process_matrix(&nv, mat, 260UL, &km, &out);
        keymap_process_matrix(&nv, mat, 500UL, &km, &out);
#if ENABLE_VIAL
        assert(out.keys[0] == 0x07U);
#else
        assert(out.keys[0] == 0U && out.mods == 0U);
#endif

        memset(mat, 0, sizeof(mat));
        keymap_process_matrix(&nv, mat, 550UL, &km, &out);
        mat[0] = (uint16_t)((1U << 4U) | (1U << 5U));
        keymap_process_matrix(&nv, mat, 600UL, &km, &out);
#if ENABLE_VIAL
        assert(out.keys[0] == 0x09U && out.mods == 0U);
#else
        assert(out.keys[0] == 0x08U && out.mods == 0x02U);
#endif
    }
}

static void test_app_round3_contracts(void) {
    keymap_output_t out;
    uint8_t uart_tx[64];
    uint8_t raw_in[32];
    uint8_t raw_out[32];
    uint8_t rid;
    uint8_t rlen;
    uint8_t rbuf[32];
    uint32_t t0;
    uint16_t slots;

    reset_env(false);
    g_app.pwr.active_is_usb = false;
    ble_bridge_set_rf24_mode(&g_app.ble, false);
    memset(&out, 0, sizeof(out));
    out.keys[0] = 0x05U;
    ble_bridge_reconnect_begin(&g_app.ble, millis(), 500U);
    assert(ble_bridge_is_reconnecting(&g_app.ble));
    (void)uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    app_dispatch_keyboard_output(&out, millis());
    app_dispatch_keyboard_output(&out, millis());
    assert(ble_bridge_queue_len(&g_app.ble) == 1U);
    assert(g_app.ble_last_out.keys[0] == 0x05U);
    {
        uint8_t step;
        for (step = 0U; step < 4U && ble_bridge_is_reconnecting(&g_app.ble); ++step) {
            (void)ble_bridge_queue_pump(&g_app.ble, millis(), true);
            clock_advance_millis(BLE_RECONNECT_PACE_MS);
        }
    }
    assert(!ble_bridge_is_reconnecting(&g_app.ble));
    assert(uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx)) > 0U);
    app_dispatch_keyboard_output(&out, millis());
    assert(uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx)) == 0U);

    reset_env(true);
    test_unlock_vial_at(millis());
    t0 = millis();
    memset(raw_in, 0, sizeof(raw_in));
    raw_in[0] = 0xFDU;
    raw_in[1] = 0x0AU;
    raw_in[2] = 0x03U;
    raw_in[3] = 0xF4U;
    raw_in[4] = 0x01U;
    app_on_raw_rx(raw_in);
    assert(app_process_raw_hid_request(t0, true));
    assert(g_app.led_test_active);
    assert(g_app.led_test_end_ms == t0 + 500UL);
    assert(led_test_esc_on() && led_test_caps_on());
    assert(usb_hid_test_take_raw(raw_out));

    reset_env(true);
    usb_hid_test_set_mounted(true);
    while (usb_hid_tx_busy()) {
        usb_hid_pump();
    }
    while (usb_hid_test_take_shared(&rid, &rlen, rbuf)) {
    }
    memset(&out, 0, sizeof(out));
    out.keys[0] = 0x04U;
    app_dispatch_keyboard_output(&out, millis());
    assert(usb_hid_test_take_shared(&rid, &rlen, rbuf));
    while (usb_hid_tx_busy()) {
        usb_hid_pump();
    }
    app_dispatch_keyboard_output(&out, millis());
    assert(!usb_hid_test_take_shared(&rid, &rlen, rbuf));
    g_app.pwr.usb_vbus_present = false;
    app_send_ble_channel_key_cmd(0x07U);
    assert(g_app.usb_last_out.keys[0] == 0U);
    app_dispatch_keyboard_output(&out, millis());
    assert(usb_hid_test_take_shared(&rid, &rlen, rbuf));

    reset_env(true);
    assert(flash_store_erase_all());
    for (slots = 0U; slots < (NV_SLOT_COUNT - 2U); ++slots) {
        assert(flash_store_save(&g_app.nv));
    }
    assert(flash_store_slot_count() == (NV_SLOT_COUNT - 2U));
    g_app.nv_dirty = false;
    assert(!app_service_nv_persistence(millis(), true, true, true));
    assert(flash_store_slot_count() == (NV_SLOT_COUNT - 2U));
    assert(flash_store_save(&g_app.nv));
    assert(flash_store_slot_count() == (NV_SLOT_COUNT - 1U));
    assert(app_service_nv_persistence(millis(), true, true, true));
    assert(flash_store_slot_count() == 1U);

    reset_env(true);
    (void)keymap_boot_hold_step(&g_app.boot_hold, true, true, millis());
    assert(keymap_boot_hold_armed(&g_app.boot_hold));
    app_ops_flush_outgoing_reports(true);
    assert(!keymap_boot_hold_armed(&g_app.boot_hold));

    (void)keymap_boot_hold_step(&g_app.boot_hold, true, true, millis());
    assert(keymap_boot_hold_armed(&g_app.boot_hold));
    app_ops_flush_outgoing_reports(false);
    assert(!keymap_boot_hold_armed(&g_app.boot_hold));
}

static void test_battery_opt_regressions(void) {
    uint32_t sleep_before;
    uint32_t t0;
    bool was_high;

    reset_env(true);
    power_save_set_override(&g_app.pwr, &g_app.ps_cfg, TRANSPORT_FORCE_BLE, &app_ps_ops);
    app_enter_soft_lock_clean();
    assert(g_app.pwr.state == PWR_STATE_SOFT_LOCK);
    assert(!g_app.pwr.active_is_usb && !g_app.pwr.wk_pin_high && !wk_pin_is_high());

    sleep_before = uart_ble_test_sleep_edge_count();
    was_high = app_radio_wake();
    assert(!was_high && wk_pin_is_high());
    app_radio_release(was_high);
    assert(!wk_pin_is_high());
    assert(uart_ble_test_sleep_edge_count() == sleep_before + 1UL);

    reset_env(false);
    assert(!g_app.pwr.active_is_usb && g_app.pwr.wk_pin_high);
    sleep_before = uart_ble_test_sleep_edge_count();
    app_radio_release(false);
    assert(uart_ble_test_sleep_edge_count() == sleep_before);

    reset_env(false);
    t0 = millis();
    assert(LED_WAKE_INDICATION_MS == 1500U && LED_WAKE_INDICATION_MS < LED_ACTIVE_INDICATION_MS);
    led_blink_pattern(1U, LED_WAKE_INDICATION_MS, 0U, t0);
    assert(led_is_blinking() && led_test_esc_on());
    led_update(false, false, false, 0U, t0 + LED_WAKE_INDICATION_MS - 1UL);
    assert(led_is_blinking() && led_test_esc_on());
    led_update(false, false, false, 0U, t0 + LED_WAKE_INDICATION_MS);
    assert(!led_is_blinking() && !led_test_esc_on());
}

#if ENABLE_VIA
static void test_via_local_unlock(void) {
    uint16_t mat[MATRIX_ROWS];
    uint8_t rx[32];
    uint8_t tx[32];
    vial_telemetry_view_t view;
    vial_actions_t act;
    uint32_t t = 5000UL;

    reset_env(true);
    memset(mat, 0, sizeof(mat));
    memset(&view, 0, sizeof(view));

    assert(vial_hid_poll_local_unlock(mat, true, t) == 0U);
    assert(!vial_hid_is_unlocked_at(t));

    mat[UNLOCK_ROW_0] = (uint16_t)(1U << UNLOCK_COL_0);
    mat[UNLOCK_ROW_1] = (uint16_t)(1U << UNLOCK_COL_1);
    assert(vial_hid_poll_local_unlock(mat, false, t) == 0U);
    t += VIAL_UNLOCK_HOLD_MS + 100UL;
    assert(vial_hid_poll_local_unlock(mat, false, t) == 0U);
    assert(!vial_hid_is_unlocked_at(t));

    assert(vial_hid_poll_local_unlock(mat, true, t) == VIAL_LOCAL_UNLOCK_CHORD_STARTED);
    t += 500UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == 0U);

    mat[0] |= (uint16_t)(1U << 5U);
    t += 100UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == 0U);
    mat[0] &= (uint16_t)~(1U << 5U);
    t += 100UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == VIAL_LOCAL_UNLOCK_CHORD_STARTED);
    t += VIAL_UNLOCK_HOLD_MS - 1UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == 0U);
    assert(!vial_hid_is_unlocked_at(t));

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x06U;
    view.uptime_ms = t;
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    assert(tx[1] == 1U);

    t += 1UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == VIAL_LOCAL_UNLOCK_TRIGGERED);
    assert(vial_hid_is_unlocked_at(t));

    rx[1] = 0x07U;
    view.uptime_ms = t;
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    assert(tx[0] == 1U && tx[1] == 0U && tx[2] == 0U);

    t += 50000UL;
    memset(rx, 0, sizeof(rx));
    rx[0] = 0x02U;
    rx[1] = 0x03U;
    rx[2] = 0U;
    view.uptime_ms = t;
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    assert(tx[0] == 0x02U);
    assert(vial_hid_is_unlocked_at(t + VIAL_UNLOCK_TIMEOUT_MS - 1UL));

    t += VIAL_UNLOCK_TIMEOUT_MS;
    vial_hid_tick(t);
    assert(!vial_hid_is_unlocked_at(t));
    assert(vial_hid_poll_local_unlock(mat, true, t) == 0U);
    t += VIAL_UNLOCK_HOLD_MS + 100UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == 0U);
    assert(!vial_hid_is_unlocked_at(t));

    memset(mat, 0, sizeof(mat));
    t += 50UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == 0U);
    mat[UNLOCK_ROW_0] = (uint16_t)(1U << UNLOCK_COL_0);
    mat[UNLOCK_ROW_1] = (uint16_t)(1U << UNLOCK_COL_1);
    t += 50UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == VIAL_LOCAL_UNLOCK_CHORD_STARTED);
    t += VIAL_UNLOCK_HOLD_MS;
    assert(vial_hid_poll_local_unlock(mat, true, t) == VIAL_LOCAL_UNLOCK_TRIGGERED);
    assert(vial_hid_is_unlocked_at(t));

    vial_hid_force_lock();
    assert(!vial_hid_is_unlocked_at(t));
    t += VIAL_UNLOCK_HOLD_MS + 100UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == 0U);
    assert(!vial_hid_is_unlocked_at(t));

    memset(mat, 0, sizeof(mat));
    t += 50UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == 0U);
    mat[UNLOCK_ROW_0] = (uint16_t)(1U << UNLOCK_COL_0);
    mat[UNLOCK_ROW_1] = (uint16_t)(1U << UNLOCK_COL_1);
    t += 50UL;
    assert(vial_hid_poll_local_unlock(mat, true, t) == VIAL_LOCAL_UNLOCK_CHORD_STARTED);
    t += VIAL_UNLOCK_HOLD_MS;
    assert(vial_hid_poll_local_unlock(mat, true, t) == VIAL_LOCAL_UNLOCK_TRIGGERED);
    assert(vial_hid_is_unlocked_at(t));
}
#endif

int main(void) {
    test_app_ctx_and_nv();
    test_app_output_and_ble_cmds();
    test_app_actions_hid_and_ops();
    test_ble_name_bridge();
    test_radio_link();
    test_remaining_common_stm32_symbols();
    test_keymap_codes_macro_and_ops();
    test_app_round3_contracts();
    test_battery_opt_regressions();
#if ENABLE_VIA
    test_via_local_unlock();
#endif
    printf("test_common_stm32 (pulse=%d): PASS\n", BOARD_WK_PULSE);
    return 0;
}
