#include "app/app.h"
#include <string.h>

bool app_radio_wake(void) {
    bool was_high = wk_pin_is_high();

    if (!was_high) {
        wk_pin_set(true);
        delay_ms(g_app.ps_cfg.ble_wake_ms ? g_app.ps_cfg.ble_wake_ms : 20UL);
    }
    return was_high;
}

void app_radio_release(bool was_high) {
    uart_ble_flush_tx();
    if (!was_high && !g_app.pwr.wk_pin_high) {
        delay_ms(20UL);
        wk_pin_sleep_edge(50UL);
    }
}

void app_send_ble_cmd_waking(uint8_t cmd) {
    bool was_high = app_radio_wake();

    if (cmd == BLE_BRIDGE_CMD_RF24_MODE) {
        (void)ble_bridge_send_rf24_mode();
    } else {
        (void)ble_bridge_send_cmd(cmd);
    }
    app_radio_release(was_high);
}

void app_request_ble_name_waking(uint8_t op, const uint8_t name[BLE_BRIDGE_NAME_MAX]) {
    bool was_high = app_radio_wake();

    (void)ble_bridge_request_name(&g_app.ble, op, name);
    app_radio_release(was_high);
}

void app_send_ble_channel_key_cmd(uint8_t cmd) {
    bool forced = power_save_channel_key_needs_ble(&g_app.pwr);

    if (cmd == BLE_BRIDGE_CMD_RF24_MODE) {
        power_save_rf24_window_open(&g_app.rf24_win, forced, g_app.pwr.override, millis());
    } else {
        power_save_rf24_window_cancel(&g_app.rf24_win);
    }
    if (forced) {
        power_save_set_override(&g_app.pwr, &g_app.ps_cfg, TRANSPORT_FORCE_BLE, &app_ps_ops);
    }
    memset(&g_app.usb_last_out, 0, sizeof(g_app.usb_last_out));
    memset(&g_app.ble_last_out, 0, sizeof(g_app.ble_last_out));
    keymap_state_swallow_held(&g_app.km, &g_app.nv, g_app.db.debounced);
    app_send_ble_cmd_waking(cmd);
}

void app_dispatch_keyboard_output(const keymap_output_t *out, uint32_t now_ms) {
    keymap_output_t eff = *out;

#ifdef DEBUG_SYNTH_KEY
    if (g_app.synth_active) {
        if ((int32_t)(now_ms - g_app.synth_end_ms) >= 0) {
            g_app.synth_active = false;
        } else {
            uint8_t i;
            eff.mods |= g_app.synth_mods;
            if (g_app.synth_kc != 0U) {
                for (i = 0U; i < 6U; ++i) {
                    if (eff.keys[i] == g_app.synth_kc) {
                        break;
                    }
                    if (eff.keys[i] == 0U) {
                        eff.keys[i] = g_app.synth_kc;
                        break;
                    }
                }
                if (g_app.synth_kc < (KEYMAP_NKRO_BYTES * 8U)) {
                    eff.nkro_bits[g_app.synth_kc / 8U] |= (uint8_t)(1U << (g_app.synth_kc % 8U));
                }
            }
        }
    }
#else
    (void)now_ms;
#endif

    if (power_save_output_blocked(&g_app.pwr)) {
        return;
    }

    if (g_app.pwr.active_is_usb) {
        if (g_app.pwr.usb_suspended || !usb_desc_is_mounted()) {
            if (!usb_desc_is_mounted()) {
                memset(&g_app.usb_last_out, 0, sizeof(g_app.usb_last_out));
            }
            return;
        }
        if (eff.nkro_active != g_app.usb_last_out.nkro_active) {
            static const uint8_t zkeys[6] = { 0 };
            static const uint8_t znkro[KEYMAP_NKRO_BYTES] = { 0 };
            usb_hid_queue_keyboard(g_app.usb_last_out.nkro_active, 0U, zkeys, znkro);
        }
        if (eff.nkro_active != g_app.usb_last_out.nkro_active
         || eff.mods != g_app.usb_last_out.mods
         || memcmp(eff.keys, g_app.usb_last_out.keys, sizeof(eff.keys)) != 0
         || memcmp(eff.nkro_bits, g_app.usb_last_out.nkro_bits, sizeof(eff.nkro_bits)) != 0) {
            usb_hid_queue_keyboard(eff.nkro_active, eff.mods, eff.keys, eff.nkro_bits);
        }
        if (eff.consumer_usage != g_app.usb_last_out.consumer_usage) {
            usb_hid_queue_consumer(eff.consumer_usage);
        }
        if (eff.system_usage != g_app.usb_last_out.system_usage) {
            usb_hid_queue_system(eff.system_usage);
        }
        g_app.usb_last_out = eff;
        usb_hid_pump();
    } else if (ble_bridge_is_reconnecting(&g_app.ble)) {
        ble_bridge_queue_push_report(&g_app.ble, eff.mods, eff.keys, eff.consumer_usage, eff.system_usage);
        g_app.ble_last_out = eff;
    } else {
        bool kbd_diff = (eff.mods != g_app.ble_last_out.mods)
                     || (memcmp(eff.keys, g_app.ble_last_out.keys, sizeof(eff.keys)) != 0);
        if (kbd_diff && ble_bridge_send_keyboard(eff.mods, eff.keys)) {
            g_app.ble_last_out.mods = eff.mods;
            memcpy(g_app.ble_last_out.keys, eff.keys, sizeof(eff.keys));
            g_app.ble_last_out.nkro_active = eff.nkro_active;
            memcpy(g_app.ble_last_out.nkro_bits, eff.nkro_bits, sizeof(eff.nkro_bits));
        }
        if ((eff.consumer_usage != g_app.ble_last_out.consumer_usage)
         && ble_bridge_send_consumer(eff.consumer_usage)) {
            g_app.ble_last_out.consumer_usage = eff.consumer_usage;
        }
        if ((eff.system_usage != g_app.ble_last_out.system_usage)
         && ble_bridge_send_system(eff.system_usage)) {
            g_app.ble_last_out.system_usage = eff.system_usage;
        }
    }
}
