#include "app/app.h"

app_ctx_t g_app;

void app_ctx_init(void) {
    g_app.nv_min_delay_ms = 300UL;
    g_app.last_ble_tx_pct = 0xFFU;
}

void app_sync_ps_cfg_from_nv(void) {
    g_app.ps_cfg.light_stop_ms = g_app.nv.light_stop_ms ? g_app.nv.light_stop_ms : 50U;
    g_app.nv.slow_idle_sec = SLOW_IDLE_SEC_DEFAULT;
    g_app.ps_cfg.slow_idle_sec = g_app.nv.slow_idle_sec;
    g_app.ps_cfg.deep_sleep_sec = g_app.nv.deep_sleep_sec;
    g_app.ps_cfg.ble_wake_ms = g_app.nv.ble_wake_ms;
    g_app.ps_cfg.arm_uart_rx_wake = false;
}

bool app_vbus_is_power_safe(bool vbus_now) {
    uint16_t min_mv = (uint16_t)(g_app.batt.low_mv + 100U);
    return vbus_now || (g_app.batt.vdda_mv >= min_mv);
}

bool app_vbus_is_power_safe_fresh(bool vbus_now) {
    if (vbus_now) {
        return true;
    }
    adc_batt_sample_hw(&g_app.batt);
    return app_vbus_is_power_safe(false);
}
