#include "keyboard/power_save.h"
#include "hal/adc_batt.h"
#include "hal/rtc_lpm.h"
#include "keyboard/keymap.h"
#include "keyboard/led.h"

static uint32_t stop_elapsed_or_fallback(const power_save_ops_t *ops, uint32_t fallback_ms) {
    if (ops->get_last_stop_elapsed_ms != 0) {
        return ops->get_last_stop_elapsed_ms();
    }
    return fallback_ms;
}

static void accumulate_tier(const power_save_ops_t *ops, uint8_t tier, uint32_t ms) {
    if (ops->accumulate_coulomb != 0 && ms > 0UL) {
        ops->accumulate_coulomb(tier, ms);
    }
}

static void accumulate_drain(
    const power_save_ctx_t *ctx,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out,
    uint8_t tier,
    uint32_t ms
) {
    if (!ctx->usb_vbus_present) {
        accumulate_tier(ops, tier, ms);
    } else if (out != 0 && ms > 0UL) {
        out->usb_charge_stop_ms += ms;
    }
}

static bool vbus_is_present_debounced(const power_save_ops_t *ops) {
    if (ops->read_vbus_debounced != 0) {
        return ops->read_vbus_debounced();
    }
    return true;
}

static void run_non_matrix_watchdog(
    power_save_ctx_t *ctx,
    const power_save_inputs_t *in,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out,
    bool effective_key_held
) {
    if (in->matrix_changed || in->forward_progress) {
        ctx->last_activity_ms = in->now_ms;
        ctx->last_progress_ms = in->now_ms;
    }
    if (!effective_key_held && in->non_matrix_keep_awake) {
        if (!ctx->keep_awake_armed) {
            ctx->keep_awake_armed = true;
            ctx->last_progress_ms = in->now_ms;
        } else if ((in->now_ms - ctx->last_progress_ms) >= KEEP_AWAKE_NO_PROGRESS_MS) {
            if (ops->send_all_keys_up != 0) {
                ops->send_all_keys_up(ctx->active_is_usb);
            }
            ctx->forced_sleep_count++;
            ctx->keep_awake_armed = false;
            out->clear_stale_predicates = true;
        }
    } else {
        ctx->keep_awake_armed = false;
    }
}

static void clear_stuck_tracking(power_save_ctx_t *ctx) {
    uint8_t r;

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        ctx->held_prev[r] = 0U;
        ctx->stuck_bits[r] = 0U;
    }
    ctx->stuck_key_active = false;
    ctx->stuck_row_mask = 0U;
}

static bool update_per_key_stuck(
    power_save_ctx_t *ctx,
    const power_save_inputs_t *in,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out
) {
    uint16_t eff_bits[MATRIX_ROWS];
    uint16_t cand_stuck[MATRIX_ROWS];
    bool any_explicit = false;
    bool new_stuck = false;
    bool other_non_stuck = false;
    bool effective_held = false;
    uint8_t valid_rm = (uint8_t)(in->active_row_mask & 0x1FU);
    uint8_t stuck_rm = 0U;
    uint8_t r;

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        eff_bits[r] = (uint16_t)(in->matrix_bits[r] & 0x7FFFU);
        if (eff_bits[r] != 0U) {
            any_explicit = true;
        }
        cand_stuck[r] = 0U;
    }
    if (!any_explicit) {
        if (!in->any_key_held || valid_rm == 0U) {
            clear_stuck_tracking(ctx);
            return in->any_key_held;
        }
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            if ((valid_rm & (uint8_t)(1U << r)) != 0U) {
                eff_bits[r] = 1U;
            }
        }
    }

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        uint8_t c;
        for (c = 0U; c < MATRIX_COLS; ++c) {
            uint16_t mask = (uint16_t)(1U << c);
            bool cur = (eff_bits[r] & mask) != 0U;
            bool prev = (ctx->held_prev[r] & mask) != 0U;

            if (!cur) {
                ctx->held_prev[r] &= (uint16_t)(~mask);
                ctx->stuck_bits[r] &= (uint16_t)(~mask);
            } else if (!prev) {
                ctx->held_prev[r] |= mask;
                ctx->stuck_bits[r] &= (uint16_t)(~mask);
                ctx->key_held_since_ms[r][c] = in->now_ms;
            } else if ((ctx->stuck_bits[r] & mask) != 0U) {
                cand_stuck[r] |= mask;
            } else if ((in->now_ms - ctx->key_held_since_ms[r][c]) >= STUCK_KEY_TIMEOUT_MS) {
                cand_stuck[r] |= mask;
                new_stuck = true;
            }
        }
        if ((eff_bits[r] & (uint16_t)(~cand_stuck[r])) != 0U) {
            other_non_stuck = true;
        }
    }

    if (new_stuck && !other_non_stuck) {
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            ctx->stuck_bits[r] = cand_stuck[r];
        }
        ctx->stuck_release_count++;
        if (ops->send_all_keys_up != 0) {
            ops->send_all_keys_up(ctx->active_is_usb);
        }
        out->release_stuck_keys = true;
    }
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (ctx->stuck_bits[r] != 0U) {
            stuck_rm |= (uint8_t)(1U << r);
        }
        if ((eff_bits[r] & (uint16_t)(~ctx->stuck_bits[r])) != 0U) {
            effective_held = true;
        }
    }
    ctx->stuck_row_mask = stuck_rm;
    ctx->stuck_key_active = (stuck_rm != 0U);
    return effective_held;
}

static void apply_transport(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops
) {
    bool want_usb;
    uint16_t ble_wake = cfg->ble_wake_ms;

    if (ble_wake > 500U) {
        ble_wake = 500U;
    }
    if (ctx->transport_init_done && ops->flush_outgoing_reports != 0) {
        ops->flush_outgoing_reports(ctx->active_is_usb);
    }
    if (!ctx->usb_vbus_present && ctx->override == TRANSPORT_FORCE_USB) {
        ctx->override = TRANSPORT_AUTO;
    }
    want_usb = ctx->usb_vbus_present && (ctx->override != TRANSPORT_FORCE_BLE);

    if (ctx->usb_vbus_present) {
        if (!ctx->usb_suspended) {
            if (!ctx->usb_clock_48m && ops->set_usb_clock != 0) {
                ctx->usb_clock_48m = ops->set_usb_clock(true);
            }
            if ((ctx->usb_clock_48m || ops->set_usb_clock == 0) && !ctx->usb_started && ops->usb_start != 0) {
                ops->usb_start();
                ctx->usb_started = true;
            }
        } else if (ctx->usb_clock_48m && ops->set_usb_clock != 0) {
            (void)ops->set_usb_clock(false);
            ctx->usb_clock_48m = false;
        }
        if (want_usb && ops->set_usb_clock != 0 && !ctx->usb_suspended && !ctx->usb_clock_48m) {
            want_usb = false;
        }

        if (want_usb) {
            if (ctx->wk_pin_high || !ctx->transport_init_done) {
                if (ops->delay_ms_fn != 0) {
                    ops->delay_ms_fn(20U);
                }
                if (ops->sleep_wk_pin != 0) {
                    ops->sleep_wk_pin(50U);
                }
                ctx->wk_pin_high = false;
            }
            ctx->active_is_usb = true;
            ctx->state = ctx->usb_suspended ? PWR_STATE_USB_SUSPENDED : PWR_STATE_USB_ACTIVE;
        } else {
            if (!ctx->wk_pin_high) {
                if (ops->set_wk_pin != 0) {
                    ops->set_wk_pin(true);
                }
                if (ops->delay_ms_fn != 0 && ble_wake > 0U) {
                    ops->delay_ms_fn(ble_wake);
                }
                ctx->wk_pin_high = true;
                if (ops->send_battery != 0) {
                    ops->send_battery();
                }
            }
            ctx->active_is_usb = false;
            ctx->state = PWR_STATE_BLE_ACTIVE;
        }
    } else {
        ctx->remote_wake_pending = false;
        ctx->remote_wake_attempted = false;
        if (ctx->usb_started && ops->usb_stop != 0) {
            ops->usb_stop();
            ctx->usb_started = false;
        }
        if ((ctx->usb_clock_48m || !ctx->transport_init_done) && ops->set_usb_clock != 0) {
            (void)ops->set_usb_clock(false);
            ctx->usb_clock_48m = false;
        }
        ctx->usb_suspended = false;
        ctx->usb_remote_wakeup_en = false;
        if (!ctx->wk_pin_high) {
            if (ops->set_wk_pin != 0) {
                ops->set_wk_pin(true);
            }
            if (ops->delay_ms_fn != 0 && ble_wake > 0U) {
                ops->delay_ms_fn(ble_wake);
            }
            ctx->wk_pin_high = true;
        }
        if (ops->send_battery != 0) {
            ops->send_battery();
        }
        ctx->active_is_usb = false;
        ctx->state = PWR_STATE_BLE_ACTIVE;
    }
    ctx->transport_init_done = true;
}

static void zero_ctx(power_save_ctx_t *ctx) {
    uint8_t *p = (uint8_t *)ctx;
    uint32_t i;

    for (i = 0U; i < (uint32_t)sizeof(*ctx); ++i) {
        p[i] = 0U;
    }
}

void power_save_init(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    bool vbus_present,
    uint32_t now_ms,
    const power_save_ops_t *ops
) {
    if (ctx == 0 || cfg == 0 || ops == 0) {
        return;
    }
    zero_ctx(ctx);
    ctx->override = TRANSPORT_AUTO;
    ctx->usb_vbus_present = vbus_present;
    ctx->soft_lock_backoff_sec = 2U;
    ctx->last_activity_ms = now_ms;
    ctx->last_progress_ms = now_ms;
    ctx->last_matrix_change_ms = now_ms;
    ctx->last_coulomb_ms = now_ms;
    apply_transport(ctx, cfg, ops);
}

void power_save_set_override(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    transport_override_t ovr,
    const power_save_ops_t *ops
) {
    if (ctx == 0 || cfg == 0 || ops == 0) {
        return;
    }
    ctx->override = ovr;
    if (ctx->state != PWR_STATE_SOFT_LOCK) {
        apply_transport(ctx, cfg, ops);
    }
}

void power_save_unlock_hold_start(power_save_ctx_t *ctx, uint32_t now_ms) {
    if (ctx != 0) {
        ctx->unlock_hold_active = true;
        ctx->unlock_hold_start_ms = now_ms;
        ctx->unlock_hold_last_ms = now_ms + POWER_SAVE_UNLOCK_SETTLE_MS;
    }
}

power_save_hold_t power_save_unlock_hold_step(power_save_ctx_t *ctx, bool held, uint32_t now_ms) {
    if (ctx == 0 || !ctx->unlock_hold_active) {
        return POWER_SAVE_HOLD_IDLE;
    }
    if (held) {
        ctx->unlock_hold_last_ms = now_ms;
        if ((int32_t)(now_ms - ctx->unlock_hold_start_ms) >= (int32_t)POWER_SAVE_UNLOCK_HOLD_MS) {
            ctx->unlock_hold_active = false;
            return POWER_SAVE_HOLD_UNLOCK;
        }
        return POWER_SAVE_HOLD_WAIT;
    }
    if ((int32_t)(now_ms - ctx->unlock_hold_last_ms) > (int32_t)POWER_SAVE_UNLOCK_BOUNCE_MS) {
        ctx->unlock_hold_active = false;
        return POWER_SAVE_HOLD_GIVE_UP;
    }
    return POWER_SAVE_HOLD_WAIT;
}

bool power_save_action_blocked(const power_save_ctx_t *ctx) {
    return ctx != 0 && ctx->state == PWR_STATE_SOFT_LOCK;
}

bool power_save_output_blocked(const power_save_ctx_t *ctx) {
    return power_save_action_blocked(ctx) || (ctx != 0 && ctx->soft_lock_swallow_until_release);
}

bool power_save_channel_key_needs_ble(const power_save_ctx_t *ctx) {
    return ctx != 0 && ctx->state != PWR_STATE_SOFT_LOCK && ctx->usb_vbus_present
        && ctx->override != TRANSPORT_FORCE_BLE;
}

void power_save_toggle_manual(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops
) {
    if (ctx == 0 || cfg == 0 || ops == 0) {
        return;
    }
    if (ctx->override == TRANSPORT_FORCE_BLE) {
        ctx->override = TRANSPORT_AUTO;
    } else if (ctx->usb_vbus_present) {
        ctx->override = TRANSPORT_FORCE_BLE;
    }
    if (ctx->state != PWR_STATE_SOFT_LOCK) {
        apply_transport(ctx, cfg, ops);
    }
}

void power_save_enter_soft_lock(
    power_save_ctx_t *ctx,
    const power_save_ops_t *ops
) {
    if (ctx == 0 || ops == 0 || ctx->state == PWR_STATE_SOFT_LOCK) {
        return;
    }
    if (ops->flush_outgoing_reports != 0) {
        ops->flush_outgoing_reports(ctx->active_is_usb);
    }
    if (ops->flush_uart_tx != 0) {
        ops->flush_uart_tx();
    }
    if (ops->delay_ms_fn != 0) {
        ops->delay_ms_fn(20U);
    }
    if (ops->sleep_wk_pin != 0) {
        ops->sleep_wk_pin(50U);
    }
    ctx->wk_pin_high = false;
    ctx->ble_relaxed = false;
    ctx->remote_wake_pending = false;
    ctx->remote_wake_attempted = false;

    if (!ctx->usb_vbus_present) {
        if (ctx->usb_started && ops->usb_stop != 0) {
            ops->usb_stop();
            ctx->usb_started = false;
        }
        if (ctx->usb_clock_48m && ops->set_usb_clock != 0) {
            (void)ops->set_usb_clock(false);
            ctx->usb_clock_48m = false;
        }
    }
    clear_stuck_tracking(ctx);
    ctx->keep_awake_armed = false;
    ctx->unlock_window_active = false;
    ctx->state = PWR_STATE_SOFT_LOCK;
    ctx->soft_lock_count++;
    ctx->soft_lock_backoff_sec = 2U;
    ctx->soft_lock_consec_crushed = 0U;
    ctx->soft_lock_swallow_until_release = true;
}

void power_save_exit_soft_lock(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops,
    bool swallow_release
) {
    if (ctx == 0 || cfg == 0 || ops == 0) {
        return;
    }
    ctx->soft_lock_backoff_sec = 2U;
    ctx->soft_lock_consec_crushed = 0U;
    ctx->soft_lock_swallow_until_release = swallow_release;
    apply_transport(ctx, cfg, ops);
}

void power_save_rf24_window_open(power_save_rf24_window_t *w, bool forced, transport_override_t current, uint32_t now_ms) {
    if (w == 0) {
        return;
    }
    if (!w->pending) {
        w->forced = forced;
        w->prev = current;
    }
    w->pending = true;
    w->start_ms = now_ms;
}

void power_save_rf24_window_cancel(power_save_rf24_window_t *w) {
    if (w != 0) {
        w->pending = false;
    }
}

power_save_rf24_action_t power_save_rf24_window_poll(power_save_rf24_window_t *w, bool ack, uint32_t now_ms) {
    power_save_rf24_action_t act;

    act.failed = false;
    act.restore = false;
    act.to = TRANSPORT_AUTO;
    if (w == 0 || !w->pending) {
        return act;
    }
    if (ack) {
        w->pending = false;
        return act;
    }
    if ((now_ms - w->start_ms) < POWER_SAVE_RF24_REPLY_MS) {
        return act;
    }
    w->pending = false;
    act.failed = true;
    act.restore = w->forced;
    act.to = w->prev;
    return act;
}

void power_save_set_ble_reconnecting(power_save_ctx_t *ctx, bool reconnecting) {
    if (ctx != 0) {
        ctx->ble_reconnecting = reconnecting;
    }
}

static void finish_soft_lock_unlock(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_inputs_t *in,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out
) {
    power_save_exit_soft_lock(ctx, cfg, ops, true);
    ctx->last_activity_ms = in->now_ms;
    ctx->last_coulomb_ms = in->now_ms;
    out->woke_from_stop = true;
    out->indicate_active = true;
    out->indicate_ms = LED_ACTIVE_INDICATION_MS;
}

static bool handle_soft_lock_tick(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_inputs_t *in,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out
) {
    uint8_t rm = 0U;
    uint16_t cm = 0U;
    uint32_t wake = WAKE_SRC_NONE;

    if (ctx->usb_vbus_present) {
        if (ctx->unlock_hold_active) {
            if (power_save_unlock_hold_step(ctx, in->unlock_combo_now, in->now_ms) == POWER_SAVE_HOLD_UNLOCK) {
                finish_soft_lock_unlock(ctx, cfg, in, ops, out);
            }
        } else if (in->unlock_combo_now) {
            power_save_unlock_hold_start(ctx, in->now_ms);
        }
        return true;
    }

    if (!in->crushed_unlock_row && !in->unlock_combo_now) {
        ctx->soft_lock_consec_crushed = 0U;
        ctx->soft_lock_backoff_sec = 2U;
    }
    if (ctx->unlock_hold_active) {
        power_save_hold_t hold = power_save_unlock_hold_step(ctx, in->unlock_combo_now, in->now_ms);

        if (hold == POWER_SAVE_HOLD_WAIT) {
            return true;
        }
        if (hold == POWER_SAVE_HOLD_UNLOCK) {
            finish_soft_lock_unlock(ctx, cfg, in, ops, out);
            return true;
        }
        ctx->spurious_wake_count++;
        if (ctx->soft_lock_consec_crushed < 255U) {
            ctx->soft_lock_consec_crushed++;
        }
    }
    if (ctx->unlock_window_active) {
        if (in->unlock_combo_now) {
            ctx->unlock_window_active = false;
            power_save_unlock_hold_start(ctx, in->now_ms);
            return true;
        }
        if ((int32_t)(in->now_ms - ctx->unlock_window_end_ms) < 0) {
            return true;
        }
        ctx->unlock_window_active = false;
        ctx->spurious_wake_count++;
        if (ctx->soft_lock_consec_crushed < 255U) {
            ctx->soft_lock_consec_crushed++;
        }
    }

    keymap_get_unlock_wake_masks(&rm, &cm);
    ctx->stop_count++;
    if (ctx->soft_lock_consec_crushed >= 2U) {
        if (ops->stop_masked != 0) {
            wake = ops->stop_masked(true, ctx->soft_lock_backoff_sec, false, false, 0U, 0U);
        }
        if (ctx->soft_lock_backoff_sec < 30U) {
            uint16_t next = (uint16_t)(ctx->soft_lock_backoff_sec * 2U);
            ctx->soft_lock_backoff_sec = (next > 30U) ? 30U : next;
        }
    } else if (ops->stop_masked != 0) {
        wake = ops->stop_masked(false, 0U, false, false, rm, cm);
    }

    ctx->usb_clock_48m = false;
    accumulate_drain(ctx, ops, out, BATT_TIER_DEEP_SLEEP, stop_elapsed_or_fallback(ops, 0UL));
    ctx->last_coulomb_ms = in->now_ms;
    ctx->last_wake_src = (uint8_t)wake;

    if ((wake & WAKE_SRC_USB) != 0U) {
        if (vbus_is_present_debounced(ops)) {
            ctx->usb_vbus_present = true;
            power_save_exit_soft_lock(ctx, cfg, ops, false);
            ctx->last_activity_ms = in->now_ms;
            out->woke_from_stop = true;
            out->indicate_active = true;
            out->indicate_ms = LED_ACTIVE_INDICATION_MS;
            return true;
        }
        ctx->spurious_wake_count++;
    }
    if ((wake & WAKE_SRC_KEY) != 0U) {
        ctx->unlock_window_active = true;
        ctx->unlock_window_end_ms = in->now_ms + POWER_SAVE_UNLOCK_WINDOW_MS;
        return true;
    }
    if ((wake & WAKE_SRC_RTC) != 0U) {
        if (ops->check_unlock_combo != 0 && ops->check_unlock_combo(POWER_SAVE_UNLOCK_CHECK_RTC_MS)) {
            power_save_unlock_hold_start(ctx, in->now_ms + POWER_SAVE_UNLOCK_CHECK_RTC_MS);
        }
    }
    return true;
}

static bool handle_usb_suspend_tick(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_inputs_t *in,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out
) {
    uint32_t wake;

    if (in->usb_suspended != ctx->usb_suspended) {
        ctx->usb_suspended = in->usb_suspended;
        ctx->remote_wake_pending = false;
        ctx->remote_wake_attempted = false;
        if (in->usb_suspended) {
            if (ctx->active_is_usb && ops->flush_outgoing_reports != 0) {
                ops->flush_outgoing_reports(true);
            }
            if (ctx->usb_clock_48m && ops->set_usb_clock != 0) {
                (void)ops->set_usb_clock(false);
                ctx->usb_clock_48m = false;
            }
            if (ctx->override == TRANSPORT_FORCE_BLE) {
                ctx->active_is_usb = false;
                ctx->state = PWR_STATE_BLE_ACTIVE;
            } else {
                if (ctx->wk_pin_high && ops->sleep_wk_pin != 0) {
                    ops->sleep_wk_pin(50U);
                    ctx->wk_pin_high = false;
                }
                ctx->state = PWR_STATE_USB_SUSPENDED;
            }
            ctx->keep_awake_armed = false;
        } else {
            apply_transport(ctx, cfg, ops);
        }
    }

    if (ctx->override == TRANSPORT_FORCE_BLE) {
        ctx->remote_wake_pending = false;
        ctx->remote_wake_attempted = false;
        return false;
    }

    if (ctx->remote_wake_pending) {
        if ((in->now_ms - ctx->remote_wake_ms) < USB_REMOTE_WAKE_TIMEOUT_MS) {
            return true;
        }
        ctx->remote_wake_pending = false;
        if (ctx->usb_clock_48m && ops->set_usb_clock != 0) {
            (void)ops->set_usb_clock(false);
            ctx->usb_clock_48m = false;
        }
        ctx->state = PWR_STATE_USB_SUSPENDED;
        ctx->keep_awake_armed = false;
        return true;
    }

    if (ctx->state != PWR_STATE_USB_SUSPENDED) {
        return true;
    }

    if (in->usb_resume_signal && vbus_is_present_debounced(ops)) {
        bool clk_ok = (ops->set_usb_clock == 0) || ops->set_usb_clock(true);
        if (clk_ok) {
            if (ops->set_usb_clock != 0) {
                ctx->usb_clock_48m = true;
            }
            ctx->remote_wake_pending = true;
            ctx->remote_wake_ms = in->now_ms;
            ctx->state = PWR_STATE_USB_ACTIVE;
            ctx->last_activity_ms = in->now_ms;
        }
        return true;
    }

    run_non_matrix_watchdog(ctx, in, ops, out, in->any_key_held);

    if (!in->any_key_held) {
        ctx->remote_wake_attempted = false;
    } else {
        if (ctx->usb_remote_wakeup_en && !ctx->remote_wake_attempted) {
            bool clk_ok = (ops->set_usb_clock == 0) || ops->set_usb_clock(true);
            if (clk_ok) {
                if (ops->set_usb_clock != 0) {
                    ctx->usb_clock_48m = true;
                }
                if (ops->usb_remote_wakeup != 0) {
                    ops->usb_remote_wakeup();
                    out->trigger_remote_wakeup = true;
                }
                ctx->remote_wake_pending = true;
                ctx->remote_wake_attempted = true;
                ctx->remote_wake_ms = in->now_ms;
                ctx->state = PWR_STATE_USB_ACTIVE;
                ctx->last_activity_ms = in->now_ms;
            }
        }
        return true;
    }

    if ((!in->non_matrix_keep_awake || out->clear_stale_predicates) && ops->stop_usb_suspend != 0) {
        wake = ops->stop_usb_suspend();
        ctx->usb_clock_48m = false;
        out->usb_charge_stop_ms += stop_elapsed_or_fallback(ops, 0UL);
        ctx->last_coulomb_ms = in->now_ms;
        if (wake != WAKE_SRC_NONE) {
            ctx->stop_count++;
            ctx->last_wake_src = (uint8_t)wake;
            out->woke_from_stop = true;
        }
        if ((wake & WAKE_SRC_KEY) != 0U && ctx->usb_remote_wakeup_en) {
            bool clk_ok = (ops->set_usb_clock == 0) || ops->set_usb_clock(true);
            if (clk_ok) {
                if (ops->set_usb_clock != 0) {
                    ctx->usb_clock_48m = true;
                }
                if (ops->usb_remote_wakeup != 0) {
                    ops->usb_remote_wakeup();
                    out->trigger_remote_wakeup = true;
                }
                ctx->remote_wake_pending = true;
                ctx->remote_wake_attempted = true;
                ctx->remote_wake_ms = in->now_ms;
                ctx->state = PWR_STATE_USB_ACTIVE;
            }
        } else if ((wake & WAKE_SRC_USB) != 0U) {
            if (vbus_is_present_debounced(ops)) {
                bool clk_ok = (ops->set_usb_clock == 0) || ops->set_usb_clock(true);
                if (clk_ok) {
                    if (ops->set_usb_clock != 0) {
                        ctx->usb_clock_48m = true;
                    }
                    ctx->remote_wake_pending = true;
                    ctx->remote_wake_ms = in->now_ms;
                    ctx->state = PWR_STATE_USB_ACTIVE;
                }
            } else {
                ctx->spurious_wake_count++;
            }
        }
        ctx->last_activity_ms = in->now_ms;
    }
    return true;
}

static void execute_ble_wake_recovery(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out
) {
    if (ops->recalibrate_lsi != 0) {
        (void)ops->recalibrate_lsi();
    }
    if (ops->set_wk_pin != 0) {
        ops->set_wk_pin(true);
    }
    ctx->wk_pin_high = true;
    if (ops->delay_ms_fn != 0 && cfg->ble_wake_ms > 0U) {
        uint16_t bw = (cfg->ble_wake_ms > 500U) ? 500U : cfg->ble_wake_ms;
        ops->delay_ms_fn(bw);
    }
    ctx->ble_reconnecting = true;
    if (ops->on_ble_reconnect_start != 0) {
        ops->on_ble_reconnect_start();
    }
    out->enter_ble_reconnecting = true;
}

bool power_save_tick(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_inputs_t *in,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out
) {
    bool effective_key_held;
    bool allow_stop;
    bool vbus_high;
    uint16_t light_ms;
    uint32_t wake = WAKE_SRC_NONE;

    if (out != 0) {
        out->woke_from_stop = false;
        out->clear_stale_predicates = false;
        out->release_stuck_keys = false;
        out->trigger_remote_wakeup = false;
        out->enter_ble_reconnecting = false;
        out->indicate_active = false;
        out->indicate_ms = 0U;
        out->usb_charge_stop_ms = 0UL;
    }
    if (ctx == 0 || cfg == 0 || in == 0 || ops == 0 || out == 0) {
        return false;
    }

    if (!ctx->usb_vbus_present && ctx->state == PWR_STATE_BLE_ACTIVE) {
        uint32_t dt = in->now_ms - ctx->last_coulomb_ms;
        accumulate_drain(ctx, ops, 0, BATT_TIER_ACTIVE, dt);
        ctx->last_coulomb_ms = in->now_ms;
    }

    ctx->usb_remote_wakeup_en = in->usb_remote_wakeup_en;

    if (ctx->soft_lock_swallow_until_release && !in->any_key_held) {
        ctx->soft_lock_swallow_until_release = false;
    }

    if (in->vbus_present != ctx->usb_vbus_present) {
        bool was_vbus = ctx->usb_vbus_present;
        ctx->usb_vbus_present = in->vbus_present;
        ctx->usb_suspended = in->usb_suspended;
        ctx->remote_wake_pending = false;
        ctx->remote_wake_attempted = false;
        ctx->last_coulomb_ms = in->now_ms;
        if (ctx->state == PWR_STATE_SOFT_LOCK) {
            if (!was_vbus && in->vbus_present) {
                power_save_exit_soft_lock(ctx, cfg, ops, false);
                ctx->last_activity_ms = in->now_ms;
                out->woke_from_stop = true;
                out->indicate_active = true;
                out->indicate_ms = LED_ACTIVE_INDICATION_MS;
            } else if (was_vbus && !in->vbus_present) {
                if (ctx->usb_started && ops->usb_stop != 0) {
                    ops->usb_stop();
                    ctx->usb_started = false;
                }
                if (ctx->usb_clock_48m && ops->set_usb_clock != 0) {
                    (void)ops->set_usb_clock(false);
                    ctx->usb_clock_48m = false;
                }
                if (ops->flush_uart_tx != 0) {
                    ops->flush_uart_tx();
                }
                if (ops->delay_ms_fn != 0) {
                    ops->delay_ms_fn(20U);
                }
                if (ops->sleep_wk_pin != 0) {
                    ops->sleep_wk_pin(50U);
                }
                ctx->wk_pin_high = false;
            }
            return out->woke_from_stop;
        }
        clear_stuck_tracking(ctx);
        apply_transport(ctx, cfg, ops);
        ctx->last_activity_ms = in->now_ms;
        ctx->last_progress_ms = in->now_ms;
        ctx->last_matrix_change_ms = in->now_ms;
    }

    if (ctx->state == PWR_STATE_SOFT_LOCK) {
        (void)handle_soft_lock_tick(ctx, cfg, in, ops, out);
        return out->woke_from_stop;
    }

    if (ctx->usb_vbus_present) {
        if (handle_usb_suspend_tick(ctx, cfg, in, ops, out)) {
            return out->woke_from_stop;
        }
    }

    allow_stop = (!ctx->usb_vbus_present) || (in->usb_suspended && ctx->override == TRANSPORT_FORCE_BLE);
    if (allow_stop) {
        effective_key_held = update_per_key_stuck(ctx, in, ops, out);
    } else {
        clear_stuck_tracking(ctx);
        effective_key_held = in->any_key_held;
    }

    run_non_matrix_watchdog(ctx, in, ops, out, effective_key_held);

    if (!allow_stop) {
        return false;
    }

    light_ms = (cfg->light_stop_ms < 10U) ? 10U : cfg->light_stop_ms;
    vbus_high = ctx->usb_vbus_present && in->usb_suspended && (ctx->override == TRANSPORT_FORCE_BLE);

    if (!effective_key_held && ctx->stuck_key_active && (!in->non_matrix_keep_awake || out->clear_stale_predicates)) {
        uint8_t unmasked = (uint8_t)(0x1FU & (uint8_t)(~ctx->stuck_row_mask));
        ctx->state = PWR_STATE_BLE_LIGHT_STOP;
        ctx->stop_count++;
        if (ops->stop_ms != 0) {
            wake = ops->stop_ms(STUCK_ROW_POLL_MS, vbus_high, unmasked, 0x7FFFU);
        }
        ctx->usb_clock_48m = false;
        accumulate_drain(ctx, ops, out, BATT_TIER_LIGHT_STOP, stop_elapsed_or_fallback(ops, STUCK_ROW_POLL_MS));
        ctx->state = PWR_STATE_BLE_ACTIVE;
        ctx->last_wake_src = (uint8_t)wake;
        ctx->last_activity_ms = in->now_ms;
        ctx->last_coulomb_ms = in->now_ms;
        out->woke_from_stop = (wake != WAKE_SRC_NONE);
        return out->woke_from_stop;
    }

    if (!effective_key_held
     && (!in->non_matrix_keep_awake || out->clear_stale_predicates)
     && ((in->now_ms - ctx->last_activity_ms) >= (uint32_t)light_ms)) {
        bool use_slow = (cfg->slow_idle_sec > 0U)
            && (cfg->deep_sleep_sec == 0U || cfg->slow_idle_sec < cfg->deep_sleep_sec);
        uint16_t first_sec = use_slow ? cfg->slow_idle_sec : cfg->deep_sleep_sec;
        bool enter_deep = false;

        ctx->state = PWR_STATE_BLE_LIGHT_STOP;
        ctx->stop_count++;
        if (ops->stop_masked != 0) {
            wake = ops->stop_masked(
                first_sec > 0U,
                first_sec,
                cfg->arm_uart_rx_wake,
                vbus_high,
                0x1FU,
                0x7FFFU
            );
        }
        ctx->usb_clock_48m = false;
        ctx->last_wake_src = (uint8_t)wake;
        if (wake == WAKE_SRC_RTC && use_slow) {
            uint32_t fallback_ms = (uint32_t)cfg->slow_idle_sec * 1000UL;
            uint16_t rem_sec = (cfg->deep_sleep_sec > cfg->slow_idle_sec)
                ? (uint16_t)(cfg->deep_sleep_sec - cfg->slow_idle_sec)
                : 0U;

            accumulate_drain(ctx, ops, out, BATT_TIER_LIGHT_STOP, stop_elapsed_or_fallback(ops, fallback_ms));
            ctx->ble_relaxed = true;
            if (ops->set_ble_relaxed != 0) {
                ops->set_ble_relaxed(true);
            }
            if (ops->flush_uart_tx != 0) {
                ops->flush_uart_tx();
            }
            ctx->stop_count++;
            if (ops->stop_masked != 0) {
                wake = ops->stop_masked(
                    rem_sec > 0U,
                    rem_sec,
                    cfg->arm_uart_rx_wake,
                    vbus_high,
                    0x1FU,
                    0x7FFFU
                );
            }
            ctx->usb_clock_48m = false;
            ctx->last_wake_src = (uint8_t)wake;
            if (wake == WAKE_SRC_RTC && rem_sec > 0U) {
                enter_deep = true;
                accumulate_drain(ctx, ops, out, BATT_TIER_LIGHT_STOP, stop_elapsed_or_fallback(ops, (uint32_t)rem_sec * 1000UL));
            } else {
                accumulate_drain(ctx, ops, out, BATT_TIER_LIGHT_STOP, stop_elapsed_or_fallback(ops, 0UL));
                ctx->ble_relaxed = false;
                if (ops->set_ble_relaxed != 0) {
                    ops->set_ble_relaxed(false);
                }
                if ((wake & WAKE_SRC_USB) != 0U && (ctx->override != TRANSPORT_FORCE_BLE)) {
                    if (!vbus_is_present_debounced(ops)) {
                        ctx->spurious_wake_count++;
                    }
                }
            }
        } else if (wake == WAKE_SRC_RTC) {
            uint32_t fallback_ms = (cfg->deep_sleep_sec > 0U) ? ((uint32_t)cfg->deep_sleep_sec * 1000UL) : 0UL;
            enter_deep = true;
            accumulate_drain(ctx, ops, out, BATT_TIER_LIGHT_STOP, stop_elapsed_or_fallback(ops, fallback_ms));
        } else {
            accumulate_drain(ctx, ops, out, BATT_TIER_LIGHT_STOP, stop_elapsed_or_fallback(ops, 0UL));
            if ((wake & WAKE_SRC_USB) != 0U && (ctx->override != TRANSPORT_FORCE_BLE)) {
                if (!vbus_is_present_debounced(ops)) {
                    ctx->spurious_wake_count++;
                }
            }
        }
        if (enter_deep) {
            bool usb_wake;
            bool real_usb_wake = false;

            ctx->ble_relaxed = false;
            ctx->state = PWR_STATE_BLE_DEEP_SLEEP;
            ctx->deep_sleep_count++;
            if (ops->flush_uart_tx != 0) {
                ops->flush_uart_tx();
            }
            if (ops->delay_ms_fn != 0) {
                ops->delay_ms_fn(20U);
            }
            if (ops->sleep_wk_pin != 0) {
                ops->sleep_wk_pin(50U);
            }
            ctx->wk_pin_high = false;
            if (ops->stop_masked != 0) {
                wake = ops->stop_masked(false, 0U, false, vbus_high, 0x1FU, 0x7FFFU);
            }
            ctx->usb_clock_48m = false;
            ctx->last_wake_src = (uint8_t)wake;
            accumulate_drain(ctx, ops, out, BATT_TIER_DEEP_SLEEP, stop_elapsed_or_fallback(ops, 0UL));
            usb_wake = (wake & WAKE_SRC_USB) != 0U;
            if (usb_wake && (ctx->override != TRANSPORT_FORCE_BLE)) {
                real_usb_wake = vbus_is_present_debounced(ops);
                if (!real_usb_wake) {
                    ctx->spurious_wake_count++;
                }
            }
            if (!real_usb_wake) {
                out->indicate_active = true;
                out->indicate_ms = LED_WAKE_INDICATION_MS;
                execute_ble_wake_recovery(ctx, cfg, ops, out);
            }
        }
        ctx->state = PWR_STATE_BLE_ACTIVE;
        ctx->last_activity_ms = in->now_ms;
        ctx->last_progress_ms = in->now_ms;
        ctx->last_coulomb_ms = in->now_ms;
        out->woke_from_stop = (wake != WAKE_SRC_NONE);
        return out->woke_from_stop;
    }

    return false;
}
