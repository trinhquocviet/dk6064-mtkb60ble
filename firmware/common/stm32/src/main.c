#include "app/app.h"
#include "stm32f4xx.h"
#include "tusb.h"
#include "hal/image_check.h"
#include "hal/bootloader.h"

int main(void) {
    uint16_t raw_mat[MATRIX_ROWS] = { 0 };
    bool woke_last = false;

    app_ctx_init();
    if (image_check_verify((const uint8_t *)(uintptr_t)APP_FLASH_BASE) == IMAGE_CHECK_BAD) {
        bootloader_jump_uf2();
    }
    gpio_clocks_init();
    clock_init_hsi_16mhz();
    bootmagic_check();
#ifndef HOST_TEST
#ifndef DEBUG_ALLOW_STOP_SWD
    DBGMCU->CR &= ~(DBGMCU_CR_DBG_SLEEP | DBGMCU_CR_DBG_STOP | DBGMCU_CR_DBG_STANDBY);
#endif
#endif
    gpio_cfg(PIN_VBUS_DET, GPIO_MODE_IN, GPIO_PULL_DOWN, GPIO_SPEED_LOW, 0U);
    gpio_set_unused_analog();

    matrix_init();
    matrix_debounce_init(&g_app.db);
    keymap_state_init(&g_app.km);
    led_init();
    wk_pin_init();
    uart_ble_init(16000000UL);
    vial_hid_init();
    usb_hid_fifo_init();
    ble_bridge_init(&g_app.ble);
    rtc_lpm_init();

    __enable_irq();

    flash_store_fill_defaults(&g_app.nv_def);
    flash_store_load(&g_app.nv, &g_app.nv_def);
    app_sync_ps_cfg_from_nv();

    adc_batt_init(&g_app.batt);
    adc_batt_sample_hw(&g_app.batt);

    usb_desc_set_raw_rx_cb(app_on_raw_rx);
    usb_desc_set_suspend_cb(app_on_usb_suspend);
    usb_desc_set_report_complete_cb(app_on_usb_report_done);

    g_app.prev_vbus = app_ops_read_vbus_debounced();
    g_app.last_loop_ms = millis();
    g_app.last_scan_ms = g_app.last_loop_ms;
    g_app.last_matrix_act_ms = g_app.last_loop_ms;
    g_app.last_batt_poll_ms = g_app.last_loop_ms;

    power_save_init(&g_app.pwr, &g_app.ps_cfg, g_app.prev_vbus, g_app.last_loop_ms, &app_ps_ops);
#if BOARD_WK_PULSE
    if (!g_app.pwr.active_is_usb) {
        ble_bridge_flush_empty();
    }
#endif
    led_blink_pattern(1U, LED_ACTIVE_INDICATION_MS, 0U, g_app.last_loop_ms);

    for (;;) {
        uint32_t now = millis();
        uint32_t dt_ms = now - g_app.last_loop_ms;
        bool vbus_now = (gpio_read(PIN_VBUS_DET) == g_app.prev_vbus) ? g_app.prev_vbus
                                                                     : app_ops_read_vbus_debounced();
        bool matrix_changed = false;
        bool km_prog = false;
        bool raw_processed = false;
        bool ble_prog = false;
        bool nv_saved = false;
        bool any_held;
        bool caps_on;
        bool sleeping;
        bool unlock_combo_now;
        uint8_t active_rows = 0U;
        uint8_t prev_ble_q;
        uint8_t r;
        ble_rx_event_t ble_rx;
        power_save_inputs_t ps_in;
        power_save_tick_out_t ps_out;
        power_save_rf24_action_t rf24_act;

        g_app.last_loop_ms = now;

        if (g_app.prev_vbus && !vbus_now) {
            vial_hid_force_lock();
        }
        if (g_app.prev_vbus != vbus_now) {
            power_save_rf24_window_cancel(&g_app.rf24_win);
        }
        g_app.prev_vbus = vbus_now;
        vial_hid_tick(now);

        if (!g_app.healthy_marked && now >= 10000UL) {
            fault_guard_mark_healthy();
            g_app.healthy_marked = true;
        }

        if (g_app.pwr.usb_started) {
            tud_task();
            usb_hid_pump();
            if (g_app.usb_report_done_flag) {
                g_app.usb_report_done_flag = false;
                usb_hid_pump();
            }
        }
        if (vbus_now) {
            if (dt_ms > 0UL) {
                adc_batt_record_usb_charge(&g_app.batt, dt_ms);
            }
        } else {
            adc_batt_record_usb_charge(&g_app.batt, 0UL);
        }

        raw_processed = app_process_raw_hid_request(now, vbus_now);

        prev_ble_q = ble_bridge_queue_len(&g_app.ble);
        if (app_radio_poll(now, vbus_now)) {
            memset(&ble_rx, 0, sizeof(ble_rx));
        } else {
            (void)ble_bridge_poll_rx(&g_app.ble, &ble_rx);
        }
        rf24_act = power_save_rf24_window_poll(&g_app.rf24_win, ble_rx.rf24_ack, now);
        if (rf24_act.restore) {
            power_save_set_override(&g_app.pwr, &g_app.ps_cfg, rf24_act.to, &app_ps_ops);
        }
        if (rf24_act.failed) {
            led_blink_pattern(3U, 60U, 60U, now);
        }
        if (ble_rx.ble_status_hint) {
            power_save_set_ble_reconnecting(&g_app.pwr, false);
            ble_bridge_request_query(&g_app.ble);
            ble_prog = true;
        }
        (void)ble_bridge_query_pump(
            &g_app.ble,
            now,
            !g_app.pwr.active_is_usb && g_app.pwr.state == PWR_STATE_BLE_ACTIVE && wk_pin_is_high()
        );
        if (ble_bridge_is_reconnecting(&g_app.ble)) {
            uint32_t prev_tf = g_app.ble.timeout_flushes;
            (void)ble_bridge_queue_pump(&g_app.ble, now, ble_rx.ble_status_hint);
            if (g_app.ble.timeout_flushes != prev_tf) {
                memset(&g_app.ble_last_out, 0, sizeof(g_app.ble_last_out));
            }
            if (!ble_bridge_is_reconnecting(&g_app.ble)) {
                power_save_set_ble_reconnecting(&g_app.pwr, false);
            }
            if ((ble_bridge_queue_len(&g_app.ble) != prev_ble_q) || (g_app.ble.timeout_flushes != prev_tf)) {
                ble_prog = true;
            }
        }

        if (woke_last || ((now - g_app.last_scan_ms) >= 1UL)) {
            uint8_t db_ms = (g_app.nv.debounce_ms >= 1U && g_app.nv.debounce_ms <= 20U) ? g_app.nv.debounce_ms : 5U;
            bool eager = (g_app.nv.debounce_flags & 0x01U) != 0U;

            g_app.last_scan_ms = now;
            matrix_scan_raw(raw_mat);
            matrix_changed = matrix_debounce_step(raw_mat, now, db_ms, eager, &g_app.db);
            if (matrix_changed) {
                g_app.last_matrix_act_ms = now;
            }
#if ENABLE_VIA
            {
                bool via_unlock_ok = vbus_now
                                  && usb_desc_is_mounted()
                                  && !usb_desc_is_suspended()
                                  && !power_save_output_blocked(&g_app.pwr);
                uint8_t lu = vial_hid_poll_local_unlock(g_app.db.debounced, via_unlock_ok, now);

                if ((lu & VIAL_LOCAL_UNLOCK_CHORD_STARTED) != 0U) {
                    keymap_state_swallow_held(&g_app.km, &g_app.nv, g_app.db.debounced);
                }
                if ((lu & VIAL_LOCAL_UNLOCK_TRIGGERED) != 0U) {
                    keymap_boot_hold_cancel(&g_app.boot_hold);
                    led_blink_pattern(4U, 150U, 150U, now);
                }
            }
#endif
            keymap_process_matrix(&g_app.nv, g_app.db.debounced, now, &g_app.km, &g_app.km_out);
            km_prog = g_app.km_out.progress_tick;
            app_handle_keymap_action_event(g_app.km_out.action_event, now, vbus_now);
            if (power_save_action_blocked(&g_app.pwr)) {
                keymap_boot_hold_cancel(&g_app.boot_hold);
            } else if (keymap_boot_hold_step(&g_app.boot_hold, g_app.km_out.action_event == QK_BOOT,
                                             keymap_kc_physically_held(&g_app.nv, g_app.db.debounced, QK_BOOT), now)
                && vial_hid_is_unlocked_at(now)) {
                g_app.boot_jump_pending = true;
                g_app.boot_jump_to_app = false;
                g_app.boot_jump_at_ms = now + 20UL;
            }
            app_dispatch_keyboard_output(&g_app.km_out, now);
        }

        if (!g_app.pwr.active_is_usb && g_app.pwr.state == PWR_STATE_BLE_ACTIVE && (now - g_app.last_batt_poll_ms) >= 60000UL) {
            g_app.last_batt_poll_ms = now;
            adc_batt_sample_hw(&g_app.batt);
            app_ops_send_battery();
        }

        if (g_app.boot_jump_pending && (int32_t)(now - g_app.boot_jump_at_ms) >= 0) {
            app_flush_nv_before_reboot(vbus_now);
            app_ops_flush_outgoing_reports(g_app.pwr.active_is_usb);
            if (g_app.boot_jump_to_app) {
                bootloader_reset_app();
            }
            bootloader_jump_uf2();
        }

        nv_saved = app_service_nv_persistence(
            now,
            vbus_now,
            (now - g_app.last_matrix_act_ms) >= 300UL,
            (now - g_app.last_matrix_act_ms) >= 1000UL
        );

        any_held = matrix_any_debounced(&g_app.db);
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            if (g_app.db.debounced[r] != 0U) {
                active_rows |= (uint8_t)(1U << r);
            }
        }

        sleeping = (g_app.pwr.state != PWR_STATE_USB_ACTIVE) && (g_app.pwr.state != PWR_STATE_BLE_ACTIVE);
        caps_on = g_app.pwr.active_is_usb ? usb_desc_caps_led_on() : ble_bridge_caps_on(&g_app.ble);
        if (sleeping) {
            g_app.led_test_active = false;
            led_update(g_app.pwr.active_is_usb, true, caps_on, g_app.nv.led_flags, now);
        } else if (g_app.led_test_active) {
            if ((int32_t)(now - g_app.led_test_end_ms) >= 0) {
                g_app.led_test_active = false;
                led_update(g_app.pwr.active_is_usb, false, caps_on, g_app.nv.led_flags, now);
            }
        } else {
            led_update(g_app.pwr.active_is_usb, false, caps_on, g_app.nv.led_flags, now);
        }

        (void)rtc_lpm_poll_recovery();

        memset(&ps_in, 0, sizeof(ps_in));
        ps_in.now_ms = now;
        ps_in.vbus_present = vbus_now;
        ps_in.usb_suspended = usb_desc_is_suspended();
        ps_in.usb_remote_wakeup_en = usb_desc_remote_wakeup_en();
        ps_in.any_key_held = any_held;
        ps_in.active_row_mask = active_rows;
        memcpy(ps_in.matrix_bits, g_app.db.debounced, sizeof(ps_in.matrix_bits));
        ps_in.matrix_changed = matrix_changed;
        ps_in.forward_progress = matrix_changed
                              || km_prog
                              || raw_processed
                              || ble_prog
                              || nv_saved
                              || led_is_blinking();
        ps_in.non_matrix_keep_awake = matrix_is_debouncing(&g_app.db)
                                   || keymap_has_pending_work(&g_app.km)
                                   || led_is_blinking()
                                   || g_app.led_test_active
                                   || g_app.boot_jump_pending
                                   || keymap_boot_hold_armed(&g_app.boot_hold)
                                   || g_app.raw_rx_pending
                                   || (g_app.nv_dirty && clock_deadline_due(g_app.nv_save_retry_pending, g_app.nv_save_retry_at_ms, now)
                                       && (flash_store_slot_count() < NV_SLOT_COUNT || app_vbus_is_power_safe(vbus_now)))
                                   || usb_hid_tx_busy()
                                   || uart_ble_tx_busy()
                                   || ble_bridge_is_reconnecting(&g_app.ble)
                                   || g_app.rf24_win.pending
                                   || radio_link_active(&g_app.radio);
#ifdef DEBUG_SYNTH_KEY
        ps_in.non_matrix_keep_awake = ps_in.non_matrix_keep_awake || g_app.synth_active;
#endif
        unlock_combo_now = keymap_check_unlock_combo(g_app.db.debounced);
        ps_in.crushed_unlock_row = keymap_unlock_wake_held(raw_mat) && !unlock_combo_now;
        ps_in.unlock_combo_now = unlock_combo_now;
        ps_in.usb_resume_signal = rtc_lpm_take_usb_wkup();

        woke_last = power_save_tick(&g_app.pwr, &g_app.ps_cfg, &ps_in, &app_ps_ops, &ps_out);
        if (woke_last && !g_app.pwr.active_is_usb) {
            ble_bridge_request_query(&g_app.ble);
        }
        rtc_lpm_set_usb_wkup_exti(g_app.pwr.state == PWR_STATE_USB_SUSPENDED);
        if (g_app.pwr.usb_vbus_present && (ps_out.usb_charge_stop_ms > 0UL)) {
            adc_batt_record_usb_charge(&g_app.batt, ps_out.usb_charge_stop_ms);
        }
        if (ps_out.indicate_active) {
            led_blink_pattern(1U, ps_out.indicate_ms ? ps_out.indicate_ms : LED_WAKE_INDICATION_MS, 0U, now);
        }
        if (ps_out.clear_stale_predicates) {
            led_blink_pattern(0U, 0U, 0U, 0UL);
            led_all_off();
            g_app.led_test_active = false;
            g_app.raw_rx_pending = false;
#ifdef DEBUG_SYNTH_KEY
            g_app.synth_active = false;
#endif
        }
        if (ps_out.release_stuck_keys) {
            keymap_state_reset_keys(&g_app.km);
            keymap_boot_hold_cancel(&g_app.boot_hold);
            keymap_state_swallow_held(&g_app.km, &g_app.nv, g_app.db.debounced);
        }

        if (!woke_last && !matrix_changed && !g_app.raw_rx_pending && !usb_hid_tx_busy()) {
            __disable_irq();
            if (millis() == now) {
                __WFI();
            }
            __enable_irq();
        }
    }
}
