#include "keyboard/power_save.h"
#include "hal/rtc_lpm.h"
#include <string.h>

static bool want_usb(const power_save_ctx_t *ctx) {
    if (ctx->override_mode == TRANSPORT_FORCE_BLE) return false;
    if (ctx->override_mode == TRANSPORT_FORCE_USB) return true;
    return ctx->usb_vbus_present;
}

static void apply_transport(power_save_ctx_t *ctx, uint32_t now_ms, const power_save_ops_t *ops) {
    bool target_usb = want_usb(ctx);
    if (target_usb) {
        if (ctx->usb_vbus_present) {
            ops->set_clock_usb();
        } else {
            /* No physical USB cable: cannot run USB transport, keep HSI */
            ops->set_clock_ble();
        }
        ops->set_wk_pin(false);
        ctx->state = PWR_STATE_USB_ACTIVE;
    } else {
        /* If USB cable is still plugged in (manual BLE_WHILE_USB override), keep USB alive!
         * Only shut down USB/PLL when actually on battery (vbus_present == false).
         */
        if (ctx->usb_vbus_present) {
            ops->set_clock_usb();
        } else {
            ops->set_clock_ble();
        }
        ops->set_wk_pin(true);
        ctx->state = PWR_STATE_BLE_ACTIVE;
    }

    if (ctx->active_is_usb != target_usb) {
        ctx->active_is_usb = target_usb;
        ctx->usb_switches++;
    }
    ctx->last_activity_ms = now_ms;
}

void power_save_init(power_save_ctx_t *ctx, bool vbus_present, uint32_t now_ms, const power_save_ops_t *ops) {
    memset(ctx, 0, sizeof(*ctx));
    ctx->usb_vbus_present = vbus_present;
    ctx->override_mode = TRANSPORT_AUTO;
    ctx->active_is_usb = !vbus_present; /* force initial switch count or reset below */
    ctx->active_start_ms = now_ms;
    apply_transport(ctx, now_ms, ops);
    ctx->usb_switches = 0U;
}

void power_save_notify_activity(power_save_ctx_t *ctx, uint32_t now_ms) {
    ctx->last_activity_ms = now_ms;
}

void power_save_set_override(power_save_ctx_t *ctx, transport_override_t mode, uint32_t now_ms, const power_save_ops_t *ops) {
    ctx->override_mode = mode;
    apply_transport(ctx, now_ms, ops);
}

void power_save_toggle_manual(power_save_ctx_t *ctx, uint32_t now_ms, const power_save_ops_t *ops) {
    if (ctx->active_is_usb) {
        power_save_set_override(ctx, TRANSPORT_FORCE_BLE, now_ms, ops);
    } else {
        power_save_set_override(ctx, ctx->usb_vbus_present ? TRANSPORT_AUTO : TRANSPORT_FORCE_USB, now_ms, ops);
    }
}

void power_save_enter_soft_lock(power_save_ctx_t *ctx, uint32_t now_ms, const power_save_ops_t *ops) {
    if (!ctx->soft_locked) {
        ctx->soft_lock_count++;
    }
    ctx->soft_locked = true;
    ctx->state = PWR_STATE_SOFT_LOCK;
    ctx->active_start_ms = now_ms;
    ctx->last_activity_ms = now_ms;
    ops->set_wk_pin(false);
    if (!ctx->usb_vbus_present) {
        ops->set_clock_ble();
    }
    if (ops->led_lock_pulse != NULL) {
        ops->led_lock_pulse();
    }
    ops->leds_off();
}

void power_save_exit_soft_lock(power_save_ctx_t *ctx, uint16_t ble_wake_ms, uint32_t now_ms, const power_save_ops_t *ops) {
    ctx->soft_locked = false;
    apply_transport(ctx, now_ms, ops);
    if (!ctx->active_is_usb) {
        if (ble_wake_ms > 0U) {
            ops->delay_ms(ble_wake_ms);
        }
        ops->led_wake_pulse(ops->now_ms());
    }
    uint32_t wake_now = ops->now_ms();
    ctx->active_start_ms = wake_now;
    ctx->last_activity_ms = wake_now;
}

bool power_save_tick(power_save_ctx_t *ctx,
                     bool vbus_present,
                     bool keys_held,
                     bool debouncing,
                     uint16_t light_stop_ms,
                     uint16_t deep_sleep_sec,
                     uint16_t ble_wake_ms,
                     uint32_t now_ms,
                     const power_save_ops_t *ops) {
    if (ctx->soft_locked) {
        /* USB plugged while locked on battery -> auto-unlock (matches lot60-ble recovery) */
        if (!ctx->usb_vbus_present && vbus_present) {
            ctx->usb_vbus_present = true;
            power_save_exit_soft_lock(ctx, ble_wake_ms, now_ms, ops);
            return true;
        }
        /* USB unplugged while locked -> stay locked and enter low-power battery STOP */
        if (ctx->usb_vbus_present && !vbus_present) {
            ctx->usb_vbus_present = false;
            ctx->active_is_usb = false;
            ctx->state = PWR_STATE_SOFT_LOCK;
            ops->set_clock_ble();
            ops->set_wk_pin(false);
            ops->leds_off();
        }
        if (ctx->usb_vbus_present) {
            /* Desk lock: keep USB/Vial alive, suppress HID reports in main.c until Space+U or CLI unlock */
            return false;
        }
        if (keys_held || debouncing) {
            return false;
        }

        ctx->awake_ms += (uint32_t)(now_ms - ctx->active_start_ms);
        uint16_t stuck_backoff_sec = 2U;
        while (ctx->soft_locked) {
            ops->leds_off();
            ops->set_wk_pin(false);
            uint32_t wake_src = (ops->enter_soft_lock_stop != NULL)
                                    ? ops->enter_soft_lock_stop(stuck_backoff_sec)
                                    : ops->enter_stop(false, 0U, false);
            ctx->last_wake_src = wake_src;
            if (wake_src & WAKE_SRC_USB) {
                ctx->usb_vbus_present = true;
                power_save_exit_soft_lock(ctx, ble_wake_ms, ops->now_ms(), ops);
                return true;
            }
            if (wake_src & WAKE_SRC_RTC) {
                /* U row held down (e.g. compressed inside bag): back off 2->4->8->16->30s */
                if (stuck_backoff_sec < 16U) {
                    stuck_backoff_sec *= 2U;
                } else {
                    stuck_backoff_sec = 30U;
                }
            }
            if (wake_src & WAKE_SRC_KEY) {
                stuck_backoff_sec = 2U;
                if (ops->check_unlock_combo != NULL && ops->check_unlock_combo()) {
                    power_save_exit_soft_lock(ctx, ble_wake_ms, ops->now_ms(), ops);
                    return true;
                }
            }
            if (wake_src == WAKE_SRC_NONE) {
                ctx->spurious_wake_count++;
                break;
            }
        }
        return false;
    }

    if (vbus_present != ctx->usb_vbus_present) {
        ctx->usb_vbus_present = vbus_present;
        if (vbus_present && ctx->override_mode == TRANSPORT_AUTO) {
            apply_transport(ctx, now_ms, ops);
            return true;
        }
        if (!vbus_present && ctx->override_mode == TRANSPORT_FORCE_USB) {
            ctx->override_mode = TRANSPORT_AUTO;
        }
        apply_transport(ctx, now_ms, ops);
        return true;
    }

    if (ctx->active_is_usb || ctx->usb_vbus_present) {
        /* Never enter STM32 STOP while USB VBUS is present (keeps USB HID & Vial alive) */
        return false;
    }

    if (keys_held || debouncing) {
        ctx->last_activity_ms = now_ms;
        return false;
    }

    if (light_stop_ms < 10U) light_stop_ms = 10U;
    if ((uint32_t)(now_ms - ctx->last_activity_ms) < light_stop_ms) {
        return false;
    }

    /* Account awake time before entering STOP */
    ctx->awake_ms += (uint32_t)(now_ms - ctx->active_start_ms);

    /* Stage 1: Light STOP (WK_PIN remains HIGH so BLE stays connected; instant wake) */
    ctx->state = PWR_STATE_BLE_LIGHT_STOP;
    ctx->stop_count++;
    ops->leds_off();

    bool arm_rtc = (deep_sleep_sec > 0U);
    uint32_t wake_src = ops->enter_stop(arm_rtc, deep_sleep_sec, true);
    ctx->last_wake_src = wake_src;

    /* Stage 2: If RTC expired without key/USB/UART wake, drop into Deep Sleep (WK_PIN LOW) */
    if (wake_src == WAKE_SRC_RTC) {
        ctx->state = PWR_STATE_BLE_DEEP_SLEEP;
        ctx->deep_sleep_count++;
        ops->set_wk_pin(false);
        ops->leds_off();

        wake_src = ops->enter_stop(false, 0U, false);
        ctx->last_wake_src = wake_src;

        if ((wake_src & WAKE_SRC_USB) == 0U) {
            /* Woken by key from Deep Sleep: bring nRF51822 back up and allow settle */
            ops->set_wk_pin(true);
            if (ble_wake_ms > 0U) {
                ops->delay_ms(ble_wake_ms);
            }
        }
    }

    if (wake_src == WAKE_SRC_NONE) {
        ctx->spurious_wake_count++;
    }

    uint32_t wake_now = ops->now_ms();
    ctx->active_start_ms = wake_now;
    ctx->last_activity_ms = wake_now;

    if (wake_src & WAKE_SRC_USB) {
        ctx->usb_vbus_present = true;
        apply_transport(ctx, wake_now, ops);
    } else {
        ctx->state = PWR_STATE_BLE_ACTIVE;
        ops->led_wake_pulse(wake_now);
    }

    return true;
}
