#include "app/app.h"
#include <string.h>
#include "hal/bootloader.h"

void app_on_raw_rx(const uint8_t buf[32]) {
    if (!g_app.raw_rx_pending && buf != 0) {
        memcpy(g_app.raw_rx_buf, buf, 32U);
        g_app.raw_rx_pending = true;
    }
}

void app_on_usb_suspend(bool suspended, bool remote_wakeup_en) {
    (void)suspended;
    (void)remote_wakeup_en;
}

void app_on_usb_report_done(uint8_t instance) {
    (void)instance;
    g_app.usb_report_done_flag = true;
}

static void app_build_vial_telemetry(uint32_t now_ms, vial_telemetry_view_t *view) {
    uint8_t r;

    memset(view, 0, sizeof(*view));
    view->uptime_ms = now_ms;
    view->sysclk_mhz = clock_sysclk_mhz();
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        view->matrix_bits[r] = g_app.db.debounced[r];
    }
    view->ble_tx_frames = ble_bridge_tx_frames();
    view->uart_rx_total = uart_ble_rx_total();
    view->uart_last_rx_len = uart_ble_get_last_rx(view->uart_last_rx);
    view->nv_slots_used = flash_store_slot_count();
    view->batt_pct = g_app.batt.pct;
    view->batt_vdda_mv = g_app.batt.vdda_mv;
    view->batt_vref_raw = g_app.batt.vref_raw;
    view->batt_sample_count = g_app.batt.sample_count;
    view->last_ble_tx_pct = g_app.last_ble_tx_pct;
    view->batt_calibrated = g_app.batt.coulomb_calibrated;
    fault_guard_read(&view->fault);
    view->ble_name_known = g_app.ble.name_known;
    memcpy(view->ble_name, g_app.ble.name, sizeof(view->ble_name));
    view->radio_info_known = g_app.ble.radio_info_known;
    memcpy(view->radio_info, g_app.ble.radio_info, sizeof(view->radio_info));
    view->radio = &g_app.radio;
}

bool app_process_raw_hid_request(uint32_t now_ms, bool vbus_now) {
    vial_telemetry_view_t view;
    vial_actions_t act;
    uint8_t rx_local[32];
    uint8_t tx_local[32];

    if (!g_app.raw_rx_pending) {
        return false;
    }
    memcpy(rx_local, g_app.raw_rx_buf, 32U);
    g_app.raw_rx_pending = false;

    app_build_vial_telemetry(now_ms, &view);
    vial_hid_process_packet(rx_local, tx_local, &g_app.nv, &g_app.pwr, &view, &act);
    usb_hid_queue_raw(tx_local);
    usb_hid_pump();

    if (act.req_save_nv || act.req_save_nv_deferred) {
        app_sync_ps_cfg_from_nv();
        app_mark_nv_dirty(now_ms, act.req_save_nv);
    }
    if (act.req_set_override) {
        power_save_set_override(&g_app.pwr, &g_app.ps_cfg, (transport_override_t)act.override_val, &app_ps_ops);
        power_save_rf24_window_cancel(&g_app.rf24_win);
    }
    if (act.req_ble_cmd) {
        app_send_ble_cmd_waking(act.ble_cmd);
    }
    if (act.req_ble_name) {
        app_request_ble_name_waking(act.ble_name_op, act.ble_name);
    }
    if (act.radio_op != VIAL_RADIO_NONE) {
        app_radio_request(&act, now_ms);
    }
    if (act.req_batt_sample) {
        adc_batt_sample_hw(&g_app.batt);
    }
    if (act.req_identify) {
        led_blink_pattern(3U, 80U, 80U, now_ms);
    }
    if (act.req_led_test) {
        g_app.led_test_active = true;
        g_app.led_test_end_ms = now_ms + act.led_test_ms;
        led_set_raw((act.led_test_mask & 0x01U) != 0U, (act.led_test_mask & 0x02U) != 0U);
    }
    if (act.req_soft_lock == 1U) {
        app_enter_soft_lock_clean();
    } else if (act.req_soft_lock == 2U) {
        power_save_exit_soft_lock(&g_app.pwr, &g_app.ps_cfg, &app_ps_ops, false);
        led_blink_pattern(1U, LED_ACTIVE_INDICATION_MS, 0U, now_ms);
    }
    if (act.req_factory_reset) {
        app_perform_factory_reset(vbus_now);
    }
    if (act.req_bootloader || act.req_reboot) {
        g_app.boot_jump_pending = true;
        g_app.boot_jump_to_app = act.req_reboot && !act.req_bootloader;
        g_app.boot_jump_at_ms = now_ms + 30UL;
    }
#ifdef DEBUG_SYNTH_KEY
    if (act.req_synth_key) {
        g_app.synth_active = true;
        g_app.synth_mods = act.synth_mods;
        g_app.synth_kc = act.synth_kc;
        g_app.synth_end_ms = now_ms + act.synth_ms;
    }
#endif
    return true;
}
