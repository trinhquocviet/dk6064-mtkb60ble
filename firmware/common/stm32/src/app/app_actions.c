#include "app/app.h"
#include "hal/bootloader.h"

void app_handle_keymap_action_event(uint16_t action_ev, uint32_t now_ms, bool vbus_now) {
    if (action_ev == 0U || power_save_action_blocked(&g_app.pwr)) {
        return;
    }
    if (action_ev == QK_BOOT) {
        return;
    }
    if (action_ev == QK_CLEAR_EEPROM) {
        if (vial_hid_is_unlocked_at(now_ms)) {
            app_perform_factory_reset(vbus_now);
        }
        return;
    }
    if (action_ev == KC_USER_BT_CH1) {
        ble_bridge_set_rf24_mode(&g_app.ble, false);
        app_send_ble_channel_key_cmd(0x07U);
    } else if (action_ev == KC_USER_BT_CH2) {
        ble_bridge_set_rf24_mode(&g_app.ble, false);
        app_send_ble_channel_key_cmd(0x08U);
    } else if (action_ev == KC_USER_BT_CH3) {
        ble_bridge_set_rf24_mode(&g_app.ble, false);
        app_send_ble_channel_key_cmd(0x09U);
    } else if (action_ev == KC_USER_RF_24G) {
        app_send_ble_channel_key_cmd(BLE_BRIDGE_CMD_RF24_MODE);
    } else if (action_ev == KC_USER_BT_PAIR) {
        app_send_ble_channel_key_cmd(0x11U);
    } else if (action_ev == KC_USER_BT_UNPAIR) {
        app_send_ble_cmd_waking(0x04U);
    } else if (action_ev == KC_USER_SOFT_LOCK) {
        app_enter_soft_lock_clean();
    } else if (action_ev == KC_USER_BATT_Q) {
        adc_batt_sample_hw(&g_app.batt);
        if (!g_app.pwr.active_is_usb && wk_pin_is_high()) {
            app_ops_send_battery();
        }
        led_blink_pattern((g_app.batt.pct > BATT_PCT_LOW) ? 2U : 4U, 80U, 80U, now_ms);
    } else if (action_ev == KC_USER_MODE_TOG) {
        power_save_toggle_manual(&g_app.pwr, &g_app.ps_cfg, &app_ps_ops);
        power_save_rf24_window_cancel(&g_app.rf24_win);
        memset(&g_app.usb_last_out, 0, sizeof(g_app.usb_last_out));
        memset(&g_app.ble_last_out, 0, sizeof(g_app.ble_last_out));
        keymap_state_swallow_held(&g_app.km, &g_app.nv, g_app.db.debounced);
    } else if (action_ev == KC_USER_HOST_TOG) {
        (void)now_ms;
    } else if (action_ev == KC_USER_NKRO_TOG) {
        g_app.nv.qsid_21_magic ^= 0x80UL;
        app_mark_nv_dirty(now_ms, false);
    }
}
