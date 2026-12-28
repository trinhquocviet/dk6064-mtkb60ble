#ifndef APP_APP_H
#define APP_APP_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "board.h"
#include "hal/fault_guard.h"
#include "hal/clock.h"
#include "hal/gpio.h"
#include "hal/rtc_lpm.h"
#include "hal/adc_batt.h"
#include "hal/flash_store.h"
#include "hal/uart_ble.h"
#include "keyboard/matrix.h"
#include "keyboard/led.h"
#include "keyboard/keymap.h"
#include "keyboard/power_save.h"
#include "protocol/usb_descriptors.h"
#include "protocol/vial_hid.h"
#include "protocol/ble_bridge.h"
#include "protocol/radio_link.h"

typedef struct {
    mtkb60ble_nv_config_t nv;
    mtkb60ble_nv_config_t nv_def;
    matrix_debounce_t db;
    keymap_state_t km;
    keymap_output_t km_out;
    adc_batt_state_t batt;
    power_save_ctx_t pwr;
    ble_bridge_state_t ble;
    radio_link_t radio;
    power_save_cfg_t ps_cfg;
    keymap_output_t usb_last_out;
    keymap_output_t ble_last_out;
    volatile bool raw_rx_pending;
    uint8_t raw_rx_buf[32];
    bool healthy_marked;
    bool nv_dirty;
    uint32_t nv_dirty_ms;
    uint32_t nv_min_delay_ms;
    bool nv_save_retry_pending;
    uint32_t nv_save_retry_at_ms;
    bool nv_compact_retry_pending;
    uint32_t nv_compact_retry_at_ms;
    uint32_t last_matrix_act_ms;
    bool boot_jump_pending;
    bool boot_jump_to_app;
    uint32_t boot_jump_at_ms;
    keymap_boot_hold_t boot_hold;
    uint8_t last_ble_tx_pct;
    uint32_t last_batt_poll_ms;
    uint32_t last_loop_ms;
    uint32_t last_scan_ms;
    bool led_test_active;
    power_save_rf24_window_t rf24_win;
    uint32_t led_test_end_ms;
    bool prev_vbus;
    bool usb_report_done_flag;
#ifdef DEBUG_SYNTH_KEY
    bool synth_active;
    uint32_t synth_end_ms;
    uint8_t synth_mods;
    uint8_t synth_kc;
#endif
} app_ctx_t;

extern app_ctx_t g_app;
extern const power_save_ops_t app_ps_ops;

void app_ctx_init(void);

void app_sync_ps_cfg_from_nv(void);
bool app_vbus_is_power_safe(bool vbus_now);
bool app_vbus_is_power_safe_fresh(bool vbus_now);
void app_mark_nv_dirty(uint32_t now_ms, bool fast);
void app_on_raw_rx(const uint8_t buf[32]);
void app_on_usb_suspend(bool suspended, bool remote_wakeup_en);
void app_on_usb_report_done(uint8_t instance);
bool app_ops_read_vbus_debounced(void);
void app_ops_flush_outgoing_reports(bool was_usb);
void app_ops_send_battery(void);
void app_enter_soft_lock_clean(void);
bool app_radio_wake(void);
void app_radio_release(bool was_high);
void app_radio_request(const vial_actions_t *act, uint32_t now_ms);
bool app_radio_poll(uint32_t now_ms, bool vbus_now);
void app_send_ble_cmd_waking(uint8_t cmd);
void app_request_ble_name_waking(uint8_t op, const uint8_t name[BLE_BRIDGE_NAME_MAX]);
void app_send_ble_channel_key_cmd(uint8_t cmd);
void app_perform_factory_reset(bool vbus_now);
void app_flush_nv_before_reboot(bool vbus_now);
bool app_service_nv_persistence(uint32_t now_ms, bool vbus_now, bool matrix_idle_300ms, bool matrix_idle_1s);
void app_dispatch_keyboard_output(const keymap_output_t *out, uint32_t now_ms);
void app_handle_keymap_action_event(uint16_t action_ev, uint32_t now_ms, bool vbus_now);
bool app_process_raw_hid_request(uint32_t now_ms, bool vbus_now);

#endif
