#ifndef KEYBOARD_POWER_SAVE_H
#define KEYBOARD_POWER_SAVE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PWR_STATE_USB_ACTIVE = 0,
    PWR_STATE_BLE_ACTIVE = 1,
    PWR_STATE_BLE_LIGHT_STOP = 2,
    PWR_STATE_BLE_DEEP_SLEEP = 3,
    PWR_STATE_SOFT_LOCK = 4
} pwr_state_t;

typedef enum {
    TRANSPORT_AUTO = 0,
    TRANSPORT_FORCE_USB = 1,
    TRANSPORT_FORCE_BLE = 2
} transport_override_t;

typedef struct {
    pwr_state_t state;
    transport_override_t override_mode;
    bool usb_vbus_present;
    bool active_is_usb;
    bool soft_locked;
    uint32_t last_activity_ms;
    uint32_t active_start_ms;
    uint32_t awake_ms;
    uint32_t stop_count;
    uint32_t deep_sleep_count;
    uint32_t soft_lock_count;
    uint32_t spurious_wake_count;
    uint32_t usb_switches;
    uint32_t last_wake_src;
} power_save_ctx_t;

typedef struct {
    void (*set_clock_usb)(void);
    void (*set_clock_ble)(void);
    void (*set_wk_pin)(bool high);
    void (*delay_ms)(uint32_t ms);
    void (*leds_off)(void);
    void (*led_wake_pulse)(uint32_t now_ms);
    void (*led_lock_pulse)(void);
    uint32_t (*enter_stop)(bool arm_rtc_wakeup, uint16_t wakeup_sec, bool arm_uart_rx_wake);
    uint32_t (*enter_soft_lock_stop)(uint16_t stuck_backoff_sec);
    bool (*check_unlock_combo)(void);
    uint32_t (*now_ms)(void);
} power_save_ops_t;

void power_save_init(power_save_ctx_t *ctx, bool vbus_present, uint32_t now_ms, const power_save_ops_t *ops);
void power_save_notify_activity(power_save_ctx_t *ctx, uint32_t now_ms);
void power_save_set_override(power_save_ctx_t *ctx, transport_override_t mode, uint32_t now_ms, const power_save_ops_t *ops);
void power_save_toggle_manual(power_save_ctx_t *ctx, uint32_t now_ms, const power_save_ops_t *ops);
void power_save_enter_soft_lock(power_save_ctx_t *ctx, uint32_t now_ms, const power_save_ops_t *ops);
void power_save_exit_soft_lock(power_save_ctx_t *ctx, uint16_t ble_wake_ms, uint32_t now_ms, const power_save_ops_t *ops);

/* Returns true if a wake event happened and matrix should be scanned immediately */
bool power_save_tick(power_save_ctx_t *ctx,
                     bool vbus_present,
                     bool keys_held,
                     bool debouncing,
                     uint16_t light_stop_ms,
                     uint16_t deep_sleep_sec,
                     uint16_t ble_wake_ms,
                     uint32_t now_ms,
                     const power_save_ops_t *ops);

#endif /* KEYBOARD_POWER_SAVE_H */
