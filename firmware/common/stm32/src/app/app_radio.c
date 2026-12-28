#include "app/app.h"

static bool s_wk_was_high;

static void link_close(void) {
    radio_link_stop(&g_app.radio);
    ble_bridge_set_muted(false);
    ble_bridge_request_query(&g_app.ble);
    app_radio_release(s_wk_was_high);
}

static void link_open(uint32_t now_ms) {
    if (radio_link_active(&g_app.radio)) {
        link_close();
    }
    s_wk_was_high = app_radio_wake();
    (void)ble_bridge_request_radio(&g_app.ble, BLE_BRIDGE_RADIO_OP_ENTER);
    uart_ble_flush_tx();
    ble_bridge_set_muted(true);
    ble_bridge_rx_reset(&g_app.ble);
    radio_link_start(&g_app.radio, now_ms);
}

void app_radio_request(const vial_actions_t *act, uint32_t now_ms) {
    bool was_high;

    switch (act->radio_op) {
        case VIAL_RADIO_INFO:
        case VIAL_RADIO_CONFIRM:
            if (radio_link_active(&g_app.radio)) {
                return;
            }
            was_high = app_radio_wake();
            (void)ble_bridge_request_radio(&g_app.ble, (act->radio_op == VIAL_RADIO_CONFIRM) ? BLE_BRIDGE_RADIO_OP_CONFIRM
                                                                                              : BLE_BRIDGE_RADIO_OP_INFO);
            app_radio_release(was_high);
            break;
        case VIAL_RADIO_OPEN:
            link_open(now_ms);
            break;
        case VIAL_RADIO_SEND:
            radio_link_note_host(&g_app.radio, now_ms);
            (void)radio_link_send(&g_app.radio, act->radio_type, act->radio_payload, act->radio_len);
            break;
        case VIAL_RADIO_CLOSE:
            if (radio_link_active(&g_app.radio)) {
                link_close();
            }
            break;
        case VIAL_RADIO_POLL:
            radio_link_note_host(&g_app.radio, now_ms);
            break;
        default:
            break;
    }
}

bool app_radio_poll(uint32_t now_ms, bool vbus_now) {
    if (!radio_link_active(&g_app.radio)) {
        return false;
    }
    if (!vbus_now || !radio_link_poll(&g_app.radio, now_ms)) {
        link_close();
        return false;
    }
    return true;
}
