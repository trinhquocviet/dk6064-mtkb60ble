#ifndef KEYBOARD_POWER_SAVE_H
#define KEYBOARD_POWER_SAVE_H

#include <stdbool.h>
#include <stdint.h>
#include "board.h"

#define USB_REMOTE_WAKE_TIMEOUT_MS 50U
#define POWER_SAVE_RF24_REPLY_MS 1500UL

typedef enum {
    PWR_STATE_USB_ACTIVE = 0U,
    PWR_STATE_USB_SUSPENDED = 1U,
    PWR_STATE_BLE_ACTIVE = 2U,
    PWR_STATE_BLE_LIGHT_STOP = 3U,
    PWR_STATE_BLE_DEEP_SLEEP = 4U,
    PWR_STATE_SOFT_LOCK = 5U
} pwr_state_t;

typedef enum {
    TRANSPORT_AUTO = 0U,
    TRANSPORT_FORCE_USB = 1U,
    TRANSPORT_FORCE_BLE = 2U
} transport_override_t;

typedef struct {
    uint16_t light_stop_ms;
    uint16_t slow_idle_sec;
    uint16_t deep_sleep_sec;
    uint16_t ble_wake_ms;
    bool arm_uart_rx_wake;
} power_save_cfg_t;

typedef struct {
    bool (*set_usb_clock)(bool usb_48mhz);
    void (*usb_start)(void);
    void (*usb_stop)(void);
    void (*usb_remote_wakeup)(void);
    void (*set_wk_pin)(bool high);
    void (*sleep_wk_pin)(uint32_t pulse_ms);
    void (*set_ble_relaxed)(bool relaxed);
    void (*flush_uart_tx)(void);
    void (*delay_ms_fn)(uint32_t ms);
    void (*flush_outgoing_reports)(bool was_usb);
    void (*send_all_keys_up)(bool is_usb);
    void (*send_battery)(void);
    uint32_t (*stop_masked)(bool arm_rtc, uint16_t sec, bool uart_wake, bool vbus_high, uint8_t rm, uint16_t cm);
    uint32_t (*stop_ms)(uint16_t ms, bool vbus_high, uint8_t rm, uint16_t cm);
    uint32_t (*stop_usb_suspend)(void);
    uint32_t (*get_last_stop_elapsed_ms)(void);
    bool (*read_vbus_debounced)(void);
    uint32_t (*recalibrate_lsi)(void);
    bool (*check_unlock_combo)(uint32_t debounce_ms);
    void (*on_ble_reconnect_start)(void);
    void (*accumulate_coulomb)(uint8_t tier, uint32_t dt_ms);
} power_save_ops_t;

typedef struct {
    uint32_t now_ms;
    bool vbus_present;
    bool usb_suspended;
    bool usb_remote_wakeup_en;
    bool any_key_held;
    uint8_t active_row_mask;
    uint16_t matrix_bits[MATRIX_ROWS];
    bool matrix_changed;
    bool forward_progress;
    bool non_matrix_keep_awake;
    bool crushed_unlock_row;
    bool unlock_combo_now;
    bool usb_resume_signal;
} power_save_inputs_t;

typedef struct {
    bool woke_from_stop;
    bool clear_stale_predicates;
    bool release_stuck_keys;
    bool trigger_remote_wakeup;
    bool enter_ble_reconnecting;
    bool indicate_active;
    uint16_t indicate_ms;
    uint32_t usb_charge_stop_ms;
} power_save_tick_out_t;

typedef struct {
    pwr_state_t state;
    transport_override_t override;
    bool transport_init_done;
    bool usb_vbus_present;
    bool usb_suspended;
    bool usb_remote_wakeup_en;
    bool usb_started;
    bool usb_clock_48m;
    bool remote_wake_pending;
    bool remote_wake_attempted;
    bool active_is_usb;
    bool wk_pin_high;
    bool ble_relaxed;
    bool ble_reconnecting;
    bool soft_lock_swallow_until_release;
    bool stuck_key_active;
    bool keep_awake_armed;
    uint8_t stuck_row_mask;
    uint8_t last_wake_src;
    uint8_t soft_lock_consec_crushed;
    bool unlock_hold_active;
    uint32_t unlock_hold_start_ms;
    uint32_t unlock_hold_last_ms;
    bool unlock_window_active;
    uint32_t unlock_window_end_ms;
    uint16_t soft_lock_backoff_sec;
    uint16_t held_prev[MATRIX_ROWS];
    uint16_t stuck_bits[MATRIX_ROWS];
    uint32_t remote_wake_ms;
    uint32_t last_activity_ms;
    uint32_t last_progress_ms;
    uint32_t last_matrix_change_ms;
    uint32_t last_coulomb_ms;
    uint32_t key_held_since_ms[MATRIX_ROWS][MATRIX_COLS];
    uint32_t stop_count;
    uint32_t deep_sleep_count;
    uint32_t forced_sleep_count;
    uint32_t spurious_wake_count;
    uint32_t soft_lock_count;
    uint32_t stuck_release_count;
} power_save_ctx_t;

void power_save_init(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    bool vbus_present,
    uint32_t now_ms,
    const power_save_ops_t *ops
);
#define POWER_SAVE_UNLOCK_HOLD_MS 3000UL
#define POWER_SAVE_UNLOCK_BOUNCE_MS 20UL
#define POWER_SAVE_UNLOCK_SETTLE_MS 20UL
#define POWER_SAVE_UNLOCK_WINDOW_MS 500UL
#define POWER_SAVE_UNLOCK_CHECK_RTC_MS 20UL

typedef enum {
    POWER_SAVE_HOLD_IDLE = 0,
    POWER_SAVE_HOLD_WAIT,
    POWER_SAVE_HOLD_UNLOCK,
    POWER_SAVE_HOLD_GIVE_UP
} power_save_hold_t;

void power_save_unlock_hold_start(power_save_ctx_t *ctx, uint32_t now_ms);
power_save_hold_t power_save_unlock_hold_step(power_save_ctx_t *ctx, bool held, uint32_t now_ms);

void power_save_set_override(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    transport_override_t ovr,
    const power_save_ops_t *ops
);
bool power_save_channel_key_needs_ble(const power_save_ctx_t *ctx);
bool power_save_action_blocked(const power_save_ctx_t *ctx);
bool power_save_output_blocked(const power_save_ctx_t *ctx);
void power_save_toggle_manual(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops
);
void power_save_enter_soft_lock(
    power_save_ctx_t *ctx,
    const power_save_ops_t *ops
);
void power_save_exit_soft_lock(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops,
    bool swallow_release
);
void power_save_set_ble_reconnecting(power_save_ctx_t *ctx, bool reconnecting);

typedef struct {
    bool pending;
    bool forced;
    transport_override_t prev;
    uint32_t start_ms;
} power_save_rf24_window_t;

typedef struct {
    bool failed;
    bool restore;
    transport_override_t to;
} power_save_rf24_action_t;

void power_save_rf24_window_open(power_save_rf24_window_t *w, bool forced, transport_override_t current, uint32_t now_ms);
void power_save_rf24_window_cancel(power_save_rf24_window_t *w);
power_save_rf24_action_t power_save_rf24_window_poll(power_save_rf24_window_t *w, bool ack, uint32_t now_ms);
bool power_save_tick(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_inputs_t *in,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out
);

#endif
