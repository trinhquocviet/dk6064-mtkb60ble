#include "app/app.h"
#include "stm32f4xx.h"
#include "tusb.h"

bool app_ops_read_vbus_debounced(void) {
    uint8_t high_cnt = 0U;
    uint8_t i;

    for (i = 0U; i < 3U; ++i) {
        if (gpio_read(PIN_VBUS_DET)) {
            high_cnt++;
        }
        if (i < 2U) {
            delay_us(50UL);
        }
    }
    return high_cnt >= 2U;
}

static bool app_ops_set_usb_clock(bool usb_48mhz) {
    if (usb_48mhz) {
        return clock_enter_usb_48mhz();
    }
    clock_init_hsi_16mhz();
    return true;
}

static void app_ops_usb_start(void) {
    memset(&g_app.usb_last_out, 0, sizeof(g_app.usb_last_out));
    usb_stack_start();
}

static void app_ops_usb_stop(void) {
    memset(&g_app.usb_last_out, 0, sizeof(g_app.usb_last_out));
    usb_stack_stop();
}

static void app_ops_usb_remote_wakeup(void) {
    (void)tud_remote_wakeup();
}

static void app_ops_send_all_keys_up(bool is_usb) {
    static const uint8_t zkeys[6] = { 0 };
    static const uint8_t znkro[KEYMAP_NKRO_BYTES] = { 0 };
    bool use_nkro = (g_app.nv.qsid_21_magic & 0x80UL) != 0UL;

    if (is_usb) {
        usb_hid_queue_keyboard(use_nkro, 0U, zkeys, znkro);
        usb_hid_queue_consumer(0U);
        usb_hid_queue_system(0U);
        usb_hid_pump();
        memset(&g_app.usb_last_out, 0, sizeof(g_app.usb_last_out));
    } else {
        ble_bridge_flush_empty();
        memset(&g_app.ble_last_out, 0, sizeof(g_app.ble_last_out));
    }
}

void app_ops_flush_outgoing_reports(bool was_usb) {
    bool use_nkro = (g_app.nv.qsid_21_magic & 0x80UL) != 0UL;

    keymap_state_reset_keys(&g_app.km);
    keymap_boot_hold_cancel(&g_app.boot_hold);
    if (was_usb) {
        uint8_t spins = 0U;
        if (!usb_desc_is_mounted()) {
            memset(&g_app.usb_last_out, 0, sizeof(g_app.usb_last_out));
            return;
        }
        usb_hid_flush_empty(use_nkro);
        while (usb_hid_tx_busy() && usb_desc_is_ready() && spins < 5U) {
            tud_task();
            usb_hid_pump();
            delay_ms(1UL);
            spins++;
        }
        memset(&g_app.usb_last_out, 0, sizeof(g_app.usb_last_out));
    } else {
        ble_bridge_reconnect_cancel(&g_app.ble);
        power_save_set_ble_reconnecting(&g_app.pwr, false);
        ble_bridge_flush_empty();
        memset(&g_app.ble_last_out, 0, sizeof(g_app.ble_last_out));
    }
}

void app_ops_send_battery(void) {
    (void)ble_bridge_send_battery(g_app.batt.pct);
    g_app.last_ble_tx_pct = g_app.batt.pct;
}

static bool app_ops_check_unlock_combo(uint32_t debounce_ms) {
    uint16_t m1[MATRIX_ROWS];
    uint16_t m2[MATRIX_ROWS];

    matrix_scan_raw(m1);
    if (!keymap_check_unlock_combo(m1)) {
        return false;
    }
    delay_ms(debounce_ms ? debounce_ms : 5UL);
    matrix_scan_raw(m2);
    return keymap_check_unlock_combo(m2);
}

static void app_ops_on_ble_reconnect_start(void) {
    if (!ble_bridge_rf24_mode(&g_app.ble)) {
        ble_bridge_reconnect_begin(&g_app.ble, millis(), (uint16_t)BLE_RECONNECT_T_RECONNECT_MS);
    }
}

static void app_ops_set_ble_relaxed(bool relaxed) {
    (void)ble_bridge_send_idle_mode(relaxed);
}

static void app_ops_accumulate_coulomb(uint8_t tier, uint32_t dt_ms) {
    adc_batt_accumulate_state(&g_app.batt, tier, dt_ms);
}

static uint32_t app_ops_stop_masked(
    bool arm_rtc_wakeup,
    uint16_t wakeup_sec,
    bool arm_uart_rx_wake,
    bool vbus_expected_high,
    uint8_t row_mask,
    uint16_t col_mask
) {
    led_set_raw(false, false);
    return lpm_enter_stop_masked_vbus(
        arm_rtc_wakeup,
        wakeup_sec,
        arm_uart_rx_wake,
        vbus_expected_high,
        row_mask,
        col_mask
    );
}

static uint32_t app_ops_stop_ms(uint16_t wakeup_ms, bool vbus_expected_high, uint8_t row_mask, uint16_t col_mask) {
    led_set_raw(false, false);
    return lpm_enter_stop_ms_vbus(wakeup_ms, vbus_expected_high, row_mask, col_mask);
}

static uint32_t app_ops_stop_usb_suspend(void) {
    led_set_raw(false, false);
    return lpm_enter_usb_suspend_stop();
}

const power_save_ops_t app_ps_ops = {
    .set_usb_clock = app_ops_set_usb_clock,
    .usb_start = app_ops_usb_start,
    .usb_stop = app_ops_usb_stop,
    .usb_remote_wakeup = app_ops_usb_remote_wakeup,
    .set_wk_pin = wk_pin_set,
    .sleep_wk_pin = wk_pin_sleep_edge,
    .set_ble_relaxed = app_ops_set_ble_relaxed,
    .flush_uart_tx = uart_ble_flush_tx,
    .delay_ms_fn = delay_ms,
    .flush_outgoing_reports = app_ops_flush_outgoing_reports,
    .send_all_keys_up = app_ops_send_all_keys_up,
    .send_battery = app_ops_send_battery,
    .stop_masked = app_ops_stop_masked,
    .stop_ms = app_ops_stop_ms,
    .stop_usb_suspend = app_ops_stop_usb_suspend,
    .get_last_stop_elapsed_ms = rtc_lpm_get_last_elapsed_ms,
    .read_vbus_debounced = app_ops_read_vbus_debounced,
    .recalibrate_lsi = rtc_lpm_calibrate_lsi,
    .check_unlock_combo = app_ops_check_unlock_combo,
    .on_ble_reconnect_start = app_ops_on_ble_reconnect_start,
    .accumulate_coulomb = app_ops_accumulate_coulomb
};

void app_enter_soft_lock_clean(void) {
    g_app.led_test_active = false;
    power_save_rf24_window_cancel(&g_app.rf24_win);
    led_blink_pattern(0U, 0U, 0U, 0UL);
    led_set_raw(false, false);
    power_save_enter_soft_lock(&g_app.pwr, &app_ps_ops);
}
