#include "rf24_core.h"

#include <string.h>

#define EVT_KIND_KEYBOARD 0U
#define EVT_KIND_MEDIA 1U

static bool unifying_link_ready(const rf24_core_t *core) {
#if RF24_RECEIVER_OLD
    (void)core;
    return false;
#else
    return core != NULL &&
           core->initialized &&
           core->backend_ready &&
           core->rx_type == RF24_RX_LOGITECH_UNIFYING &&
           core->unifying.paired &&
           core->unifying.bonded_addr_active &&
           !rf24_core_is_pairing(core);
#endif
}

static bool any_link_ready(const rf24_core_t *core) {
    if (core == NULL || !core->initialized || !core->backend_ready) {
        return false;
    }
#if RF24_RECEIVER_OLD
    return core->legacy.configured;
#else
    return unifying_link_ready(core);
#endif
}

static uint8_t tier_for_idle(uint32_t idle_ms) {
    if (idle_ms >= RF24_RUNNER_IDLE60_AT_MS) {
        return 2U;
    }
    if (idle_ms >= RF24_RUNNER_IDLE30_AT_MS) {
        return 1U;
    }
    return 0U;
}

static uint32_t poll_ms_for_tier(uint8_t tier) {
    if (tier >= 2U) {
        return RF24_RUNNER_KA_IDLE60_POLL_MS;
    }
    if (tier == 1U) {
        return RF24_RUNNER_KA_IDLE30_POLL_MS;
    }
    return RF24_RUNNER_KA_CONNECT_POLL_MS;
}

static uint16_t rx_ms_for_tier(uint8_t tier) {
    if (tier >= 2U) {
        return RF24_RUNNER_KA_IDLE60_RX_MS;
    }
    if (tier == 1U) {
        return RF24_RUNNER_KA_IDLE30_RX_MS;
    }
    return RF24_RUNNER_KA_CONNECT_RX_MS;
}

static bool time_reached(uint32_t now_ms, uint32_t target_ms) {
    return (int32_t)(now_ms - target_ms) >= 0;
}

static uint32_t time_until_clamped(uint32_t now_ms, uint32_t target_ms) {
    int32_t diff = (int32_t)(target_ms - now_ms);

    return (diff <= 0) ? 1UL : (uint32_t)diff;
}

static bool queue_has_kind(const rf24_runner_t *r, uint8_t kind) {
    uint8_t i;

    for (i = 0U; i < r->q_len; i++) {
        uint8_t idx = (uint8_t)((r->q_head + i) % RF24_RUNNER_QUEUE_CAP);
        if (r->queue[idx].kind == kind) {
            return true;
        }
    }
    return false;
}

static void note_media_drop(rf24_runner_t *r) {
    if (r->media_down && queue_has_kind(r, EVT_KIND_MEDIA)) {
        r->media_lost = true;
    }
}

static void queue_push(rf24_runner_t *r, const rf24_queued_evt_t *evt) {
    uint8_t idx;

    if (r->q_len >= RF24_RUNNER_QUEUE_CAP) {
        if (r->media_down && r->queue[r->q_head].kind == EVT_KIND_MEDIA) {
            r->media_lost = true;
        }
        r->q_head = (uint8_t)((r->q_head + 1U) % RF24_RUNNER_QUEUE_CAP);
        r->q_len--;
        r->queue_drops++;
    }
    idx = (uint8_t)((r->q_head + r->q_len) % RF24_RUNNER_QUEUE_CAP);
    r->queue[idx] = *evt;
    r->q_len++;
}

static void queue_pop(rf24_runner_t *r) {
    if (r->q_len == 0U) {
        return;
    }
    r->q_head = (uint8_t)((r->q_head + 1U) % RF24_RUNNER_QUEUE_CAP);
    r->q_len--;
}

static void queue_clear(rf24_runner_t *r) {
    note_media_drop(r);
    r->q_head = 0U;
    r->q_len = 0U;
    r->stall_active = false;
    r->retry_armed = false;
}

static bool kbd_has_key_down(const rf24_kbd_report_t *rep) {
    size_t i;

    if (rep == NULL) {
        return false;
    }
    if (rep->mods != 0U) {
        return true;
    }
    for (i = 0U; i < 6U; i++) {
        if (rep->keys[i] != 0U) {
            return true;
        }
    }
    return false;
}

static bool is_transient_send_err(rf24_err_t err) {
    return err == RF24_ERR_RADIO_IO ||
           err == RF24_ERR_STORAGE ||
           err == RF24_ERR_TIMEOUT;
}

static void clear_pending_reports(rf24_runner_t *r) {
    queue_clear(r);
    r->has_latest_kbd = false;
    r->kbd_pending_delivery = false;
    r->deferred_kbd = false;
    r->deferred_after_stop = false;
    r->stall_halted = false;
    r->has_latest_media = false;
    r->latest_is_media = false;
}

static void flush_deferred_kbd(rf24_runner_t *r, uint32_t now_ms) {
    rf24_queued_evt_t evt;

    if (!r->deferred_kbd || !r->kbd_pending_delivery) {
        r->deferred_kbd = false;
        r->deferred_after_stop = false;
        return;
    }
    memset(&evt, 0, sizeof(evt));
    evt.kind = EVT_KIND_KEYBOARD;
    if (r->deferred_after_stop ||
        (kbd_has_key_down(&r->latest_kbd) &&
         (uint32_t)(now_ms - r->latest_kbd_ms) >= RF24_RUNNER_DROP_AFTER_MS)) {
        memset(&evt.kbd, 0, sizeof(evt.kbd));
    } else {
        evt.kbd = r->latest_kbd;
    }
    r->deferred_kbd = false;
    r->deferred_after_stop = false;
    r->latest_kbd = evt.kbd;
    r->latest_kbd_ms = now_ms;
    queue_push(r, &evt);
}

static void led_start(rf24_runner_t *r, rf24_led_pattern_t pat, uint32_t now_ms) {
    if (r == NULL) {
        return;
    }
    r->led_pattern = pat;
    r->led_phase = 0U;
    switch (pat) {
    case RF24_LED_PAIRING:
        r->led_on = true;
        r->led_deadline_ms = now_ms + RF24_LED_PAIR_ON_MS;
        break;
    case RF24_LED_CONNECTED:
        r->led_on = true;
        r->led_deadline_ms = now_ms + RF24_LED_CONN_ON_MS;
        break;
    case RF24_LED_PAIR_FAIL:
        r->led_on = true;
        r->led_deadline_ms = now_ms + RF24_LED_FAIL_ON_MS;
        break;
    case RF24_LED_UNPAIRED:
        r->led_on = true;
        r->led_deadline_ms = now_ms + RF24_LED_UNPAIR_ON_MS;
        break;
    case RF24_LED_OFF:
    default:
        r->led_pattern = RF24_LED_OFF;
        r->led_on = false;
        r->led_deadline_ms = now_ms;
        break;
    }
}

static void pull_ka_earlier(rf24_runner_t *r, uint32_t target_ms) {
    if (time_reached(r->next_ka_ms, target_ms)) {
        r->next_ka_ms = target_ms;
    }
}

static void record_no_ack_fail(rf24_runner_t *r, uint32_t now_ms) {
    if (r->consec_fail == 0U) {
        r->loss_start_ms = now_ms;
    }
    if (r->consec_fail < 255U) {
        r->consec_fail++;
    }
    if (r->consec_fail >= RF24_RUNNER_RECONNECT_FAIL_THRESHOLD &&
        (uint32_t)(now_ms - r->loss_start_ms) >= RF24_RUNNER_RECONNECT_AFTER_LOSS_MS &&
        unifying_link_ready(r->core) &&
        !r->reconnect_pending) {
        r->reconnect_pending = true;
        r->reconnect_paused = false;
        r->reconnect_fail_start_ms = now_ms;
        r->reconnect_backoff_ms = 0UL;
        r->next_reconnect_ms = now_ms;
    }
}

static rf24_err_t attempt_reconnect(rf24_runner_t *r, uint32_t now_ms, uint16_t rx_ms) {
    rf24_err_t err;

    r->reconnect_attempts++;
    err = rf24_core_reconnect(r->core, rx_ms);
    if (err == RF24_OK) {
        r->reconnect_ok++;
        r->reconnect_pending = false;
        r->reconnect_paused = false;
        r->reconnect_backoff_ms = 0UL;
        r->consec_fail = 0U;
        r->retry_armed = false;
        r->stall_halted = false;
        r->link_halted = false;
        r->next_ka_ms = now_ms + RF24_RUNNER_KA_CONNECT_POLL_MS;
        if (r->show_connected) {
            r->show_connected = false;
            led_start(r, RF24_LED_CONNECTED, now_ms);
        }
        flush_deferred_kbd(r, now_ms);
        return RF24_OK;
    }
    if (err != RF24_ERR_UNCONFIRMED &&
        err != RF24_ERR_COUNTER_EXHAUSTED &&
        err != RF24_ERR_NOT_PAIRED) {
        if (!r->reconnect_pending && !r->reconnect_paused) {
            r->reconnect_fail_start_ms = now_ms;
        }
        if (r->q_len == 0U &&
            (uint32_t)(now_ms - r->reconnect_fail_start_ms) >= RF24_RUNNER_RECONNECT_GIVEUP_MS) {
            r->reconnect_pending = false;
            r->reconnect_paused = true;
            r->reconnect_backoff_ms = 0UL;
            if (r->deferred_kbd) {
                r->deferred_after_stop = true;
                if (kbd_has_key_down(&r->latest_kbd)) {
                    memset(&r->latest_kbd, 0, sizeof(r->latest_kbd));
                }
            }
        } else {
            uint32_t b = (r->reconnect_backoff_ms == 0UL)
                             ? RF24_RUNNER_RECONNECT_BACKOFF_INIT_MS
                             : (r->reconnect_backoff_ms * 2UL);
            if (b > RF24_RUNNER_RECONNECT_BACKOFF_MAX_MS) {
                b = RF24_RUNNER_RECONNECT_BACKOFF_MAX_MS;
            }
            r->reconnect_pending = true;
            r->reconnect_paused = false;
            r->reconnect_backoff_ms = b;
            r->next_reconnect_ms = now_ms + b;
        }
    } else {
        r->reconnect_pending = false;
        r->reconnect_paused = false;
        r->reconnect_backoff_ms = 0UL;
        r->link_halted = true;
        clear_pending_reports(r);
    }
    return err;
}

static void send_all_keys_up(rf24_runner_t *r) {
    rf24_kbd_report_t zero;

    if (!any_link_ready(r->core)) {
        return;
    }
    if (r->kbd_maybe_down) {
        memset(&zero, 0, sizeof(zero));
        if (rf24_core_send_keyboard(r->core, &zero) == RF24_OK) {
            r->kbd_maybe_down = false;
        }
    }
#if !RF24_RECEIVER_OLD
    if ((r->latest_is_media && r->has_latest_media && r->latest_media != 0U) ||
        r->media_down) {
        if (rf24_core_send_media(r->core, 0U) == RF24_OK) {
            r->media_down = false;
            r->media_lost = false;
        }
    }
#endif
}

#if !RF24_RECEIVER_OLD
void rf24_init_kbd_pair_cfg(unifying_pair_cfg_t *cfg,
                            const uint8_t dev_wpid[2],
                            const uint8_t dev_serial[4],
                            const uint8_t *dev_name,
                            uint8_t dev_name_len,
                            uint8_t battery_pct,
                            bool protocol_confirmed) {
    uint8_t nlen = dev_name_len;

    if (cfg == NULL) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    if (dev_wpid != NULL) {
        cfg->dev_wpid[0] = dev_wpid[0];
        cfg->dev_wpid[1] = dev_wpid[1];
    }
    if (dev_serial != NULL) {
        memcpy(cfg->dev_serial, dev_serial, 4U);
    }
    if (dev_name != NULL && nlen > 0U) {
        if (nlen > UNIFYING_MAX_NAME_LEN) {
            nlen = UNIFYING_MAX_NAME_LEN;
        }
        memcpy(cfg->dev_name, dev_name, nlen);
        cfg->dev_name_len = nlen;
    }
    cfg->caps = 0x0DU;
    cfg->nonzero_tag = 0x1AU;
    cfg->report_types[0] = 0x1EU;
    cfg->report_types[1] = 0x40U;
    cfg->report_types[2] = 0x00U;
    cfg->report_types[3] = 0x00U;
    cfg->usability = 0x04U;
    cfg->step_markers[0] = 0x01U;
    cfg->step_markers[1] = 0x02U;
    cfg->step_markers[2] = 0x03U;
    cfg->battery_pct = (battery_pct > 100U) ? 100U : battery_pct;
    cfg->final_use_0x4f = true;
    cfg->protocol_confirmed = protocol_confirmed;
}
#endif

uint8_t rf24_boot_mode_encode(bool rf24_active) {
    return rf24_active ? RF24_GPREGRET_MAGIC_VAL : 0x00U;
}

bool rf24_boot_mode_decode(uint8_t gpregret) {
    return gpregret == RF24_GPREGRET_MAGIC_VAL;
}

bool rf24_boot_should_enter(bool force_ble, uint8_t gpregret, bool nv_mode_rf24) {
    if (force_ble) {
        return false;
    }
    return rf24_boot_mode_decode(gpregret) || nv_mode_rf24;
}

void rf24_runner_init(rf24_runner_t *r, rf24_core_t *core, uint32_t now_ms) {
    if (r == NULL) {
        return;
    }
    memset(r, 0, sizeof(*r));
    r->core = core;
    r->last_activity_ms = now_ms;
    r->next_ka_ms = now_ms + RF24_RUNNER_KA_CONNECT_POLL_MS;
}

rf24_err_t rf24_runner_on_enter(rf24_runner_t *r, uint32_t now_ms, bool allow_auto_pair) {
    if (r == NULL || r->core == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    clear_pending_reports(r);
    r->link_halted = false;
    r->active = true;
    r->sleeping = false;
    r->consec_fail = 0U;
    r->reconnect_pending = false;
    r->reconnect_paused = false;
    r->reconnect_fail_start_ms = 0UL;
    r->reconnect_backoff_ms = 0UL;
    r->last_activity_ms = now_ms;
    r->ka_tier = 0U;
    r->next_ka_ms = now_ms + RF24_RUNNER_KA_CONNECT_POLL_MS;
    r->was_pairing = rf24_core_is_pairing(r->core);
    r->show_connected = allow_auto_pair;
    r->caps_sent = false;
#if !RF24_RECEIVER_OLD
    r->core->unifying.led_valid = false;
#endif
    led_start(r, RF24_LED_OFF, now_ms);

#if RF24_RECEIVER_OLD
    if (allow_auto_pair) {
        led_start(r, RF24_LED_CONNECTED, now_ms);
    }
    return RF24_OK;
#else
    if (unifying_link_ready(r->core)) {
        return attempt_reconnect(r, now_ms, RF24_RUNNER_KA_CONNECT_RX_MS);
    }
    if (allow_auto_pair && !rf24_core_is_paired(r->core)) {
        rf24_err_t perr = rf24_core_start_pairing(r->core);
        if (perr == RF24_OK) {
            r->was_pairing = true;
            led_start(r, RF24_LED_PAIRING, now_ms);
            return RF24_OK;
        }
        if (perr == RF24_ERR_UNCONFIRMED) {
            return RF24_OK;
        }
        return perr;
    }
    return RF24_OK;
#endif
}

rf24_err_t rf24_runner_on_wake(rf24_runner_t *r, uint32_t now_ms) {
    if (r == NULL || r->core == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    r->active = true;
    r->sleeping = false;
    r->show_connected = false;
    r->reconnect_paused = false;
    r->stall_halted = false;
    r->link_halted = false;
    r->last_activity_ms = now_ms;
    r->ka_tier = 0U;
    r->next_ka_ms = now_ms + RF24_RUNNER_KA_CONNECT_POLL_MS;
    if (unifying_link_ready(r->core)) {
        return attempt_reconnect(r, now_ms, RF24_RUNNER_KA_CONNECT_RX_MS);
    }
    return RF24_OK;
}

void rf24_runner_on_sleep(rf24_runner_t *r) {
    if (r == NULL) {
        return;
    }
    if (rf24_core_is_pairing(r->core)) {
        (void)rf24_core_cancel_pairing(r->core);
    }
    send_all_keys_up(r);
    rf24_core_clear_pending_kbd(r->core);
    clear_pending_reports(r);
    r->reconnect_pending = false;
    r->reconnect_paused = false;
    r->was_pairing = false;
    r->led_pattern = RF24_LED_OFF;
    r->led_on = false;
    r->sleeping = true;
}

void rf24_runner_on_exit(rf24_runner_t *r) {
    if (r == NULL) {
        return;
    }
    if (rf24_core_is_pairing(r->core)) {
        (void)rf24_core_cancel_pairing(r->core);
    }
    send_all_keys_up(r);
    rf24_core_clear_pending_kbd(r->core);
    clear_pending_reports(r);
    r->reconnect_pending = false;
    r->reconnect_paused = false;
    r->was_pairing = false;
    r->led_pattern = RF24_LED_OFF;
    r->led_on = false;
    r->active = false;
    r->sleeping = true;
}

rf24_err_t rf24_runner_prepare_pair(rf24_runner_t *r) {
    if (r == NULL || r->core == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (rf24_core_get_rx_type(r->core) != RF24_RX_LOGITECH_UNIFYING) {
        return RF24_ERR_UNSUPPORTED;
    }
    send_all_keys_up(r);
    rf24_core_clear_pending_kbd(r->core);
    clear_pending_reports(r);
    r->link_halted = false;
    r->reconnect_pending = false;
    r->reconnect_paused = false;
    r->consec_fail = 0U;
    if (r->core->initialized && r->core->hal.now_ms != NULL) {
        led_start(r, RF24_LED_PAIRING, r->core->hal.now_ms(r->core->hal.ctx));
    }
    return RF24_OK;
}

rf24_err_t rf24_runner_unpair(rf24_runner_t *r) {
    rf24_err_t err;
    uint32_t now_ms;

    if (r == NULL || r->core == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (rf24_core_is_pairing(r->core)) {
        (void)rf24_core_cancel_pairing(r->core);
    }
    if (unifying_link_ready(r->core)) {
        send_all_keys_up(r);
    }
    clear_pending_reports(r);
    r->link_halted = false;
    r->reconnect_pending = false;
    r->reconnect_paused = false;
    r->was_pairing = false;
    r->consec_fail = 0U;
    err = rf24_core_wipe_keys(r->core);
    if (err == RF24_OK) {
        now_ms = r->core->hal.now_ms(r->core->hal.ctx);
        led_start(r, RF24_LED_UNPAIRED, now_ms);
    }
    return err;
}

rf24_err_t rf24_runner_enqueue_keyboard(rf24_runner_t *r,
                                        const rf24_kbd_report_t *rep,
                                        uint32_t now_ms) {
    rf24_queued_evt_t evt;

    if (r == NULL || r->core == NULL || rep == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!r->active || r->sleeping || rf24_core_is_pairing(r->core)) {
        return RF24_ERR_INVALID_STATE;
    }
    memset(&evt, 0, sizeof(evt));
    evt.kind = EVT_KIND_KEYBOARD;
    evt.kbd = *rep;

    r->has_latest_kbd = true;
    r->kbd_pending_delivery = true;
    r->latest_kbd = *rep;
    r->latest_kbd_ms = now_ms;
    r->latest_is_media = false;
    r->last_activity_ms = now_ms;
    r->ka_tier = 0U;
    if (r->reconnect_paused) {
        r->reconnect_paused = false;
        r->reconnect_pending = true;
        r->reconnect_backoff_ms = 0UL;
        r->reconnect_fail_start_ms = now_ms;
        r->next_reconnect_ms = now_ms;
        r->stall_halted = false;
        r->deferred_kbd = false;
        r->deferred_after_stop = false;
    } else if (r->stall_halted) {
        r->deferred_kbd = true;
        r->deferred_after_stop = false;
        return RF24_OK;
    }

    queue_push(r, &evt);
    return RF24_OK;
}

rf24_err_t rf24_runner_enqueue_media(rf24_runner_t *r, uint16_t usage, uint32_t now_ms) {
    rf24_queued_evt_t evt;

    if (r == NULL || r->core == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!r->active || r->sleeping || rf24_core_is_pairing(r->core)) {
        return RF24_ERR_INVALID_STATE;
    }
    memset(&evt, 0, sizeof(evt));
    evt.kind = EVT_KIND_MEDIA;
    evt.media_usage = usage;

    r->has_latest_media = true;
    r->latest_media = usage;
    r->latest_is_media = true;
    r->last_activity_ms = now_ms;
    r->ka_tier = 0U;
    if (r->reconnect_paused) {
        r->reconnect_paused = false;
        r->reconnect_pending = true;
        r->reconnect_backoff_ms = 0UL;
        r->reconnect_fail_start_ms = now_ms;
        r->next_reconnect_ms = now_ms;
        r->stall_halted = false;
        r->deferred_kbd = false;
        r->deferred_after_stop = false;
    } else if (r->stall_halted) {
        if (r->media_down) {
            r->media_lost = true;
        }
        return RF24_OK;
    }

    queue_push(r, &evt);
    return RF24_OK;
}

rf24_err_t rf24_runner_poll(rf24_runner_t *r, uint32_t now_ms) {
    rf24_err_t err = RF24_OK;

    if (r == NULL || r->core == NULL) {
        return RF24_ERR_INVALID_ARG;
    }
    if (!r->active || r->sleeping) {
        return RF24_OK;
    }

    if (rf24_core_is_pairing(r->core)) {
        r->was_pairing = true;
        err = rf24_core_poll(r->core);
        if (!rf24_core_is_pairing(r->core)) {
            r->was_pairing = false;
            r->last_activity_ms = now_ms;
            r->ka_tier = 0U;
            r->next_ka_ms = now_ms + RF24_RUNNER_KA_CONNECT_POLL_MS;
            r->consec_fail = 0U;
            r->show_connected = false;
#if !RF24_RECEIVER_OLD
            if (r->core->unifying.pair_state == UNIFY_PAIR_DONE) {
                r->reconnect_pending = false;
                r->link_halted = false;
                led_start(r, RF24_LED_CONNECTED, now_ms);
            } else if (r->core->unifying.pair_state == UNIFY_PAIR_FAILED) {
                led_start(r, RF24_LED_PAIR_FAIL, now_ms);
                if (unifying_link_ready(r->core)) {
                    r->reconnect_pending = true;
                    r->reconnect_paused = false;
                    r->reconnect_fail_start_ms = now_ms;
                    r->reconnect_backoff_ms = 0UL;
                    r->next_reconnect_ms = now_ms;
                } else {
                    r->reconnect_pending = false;
                }
            } else {
                r->reconnect_pending = false;
                led_start(r, RF24_LED_OFF, now_ms);
            }
#endif
        }
        return err;
    }
    if (r->was_pairing) {
        r->was_pairing = false;
        r->last_activity_ms = now_ms;
        r->ka_tier = 0U;
        r->next_ka_ms = now_ms + RF24_RUNNER_KA_CONNECT_POLL_MS;
    }

    if (r->q_len > 0U && r->stall_active &&
        (uint32_t)(now_ms - r->stall_start_ms) >= RF24_RUNNER_DROP_AFTER_MS) {
        uint32_t first_stall = r->stall_start_ms;
        bool keep_kbd = r->has_latest_kbd && r->kbd_pending_delivery;

        r->queue_drops += (uint32_t)r->q_len;
        queue_clear(r);
        r->has_latest_media = false;
        r->latest_is_media = false;
        if (r->consec_fail > 0U && unifying_link_ready(r->core)) {
            r->stall_halted = true;
            r->deferred_kbd = keep_kbd;
            r->deferred_after_stop = false;
            if (!r->reconnect_pending && !r->reconnect_paused) {
                r->reconnect_pending = true;
                r->reconnect_fail_start_ms = first_stall;
                r->reconnect_backoff_ms = 0UL;
                r->next_reconnect_ms = now_ms;
            }
        } else {
            r->stall_halted = false;
            r->deferred_kbd = false;
            r->deferred_after_stop = false;
            r->kbd_pending_delivery = false;
            r->has_latest_kbd = false;
        }
    }

    if (r->reconnect_pending && unifying_link_ready(r->core) &&
        time_reached(now_ms, r->next_reconnect_ms)) {
        uint8_t tier = tier_for_idle((uint32_t)(now_ms - r->last_activity_ms));
        err = attempt_reconnect(r, now_ms, rx_ms_for_tier(tier));
        if (err != RF24_OK) {
            return err;
        }
    }

    while (r->q_len > 0U) {
        const rf24_queued_evt_t *head = &r->queue[r->q_head];

        if (r->retry_armed && !time_reached(now_ms, r->next_tx_ms)) {
            break;
        }
        if (head->kind == EVT_KIND_KEYBOARD) {
            if (kbd_has_key_down(&head->kbd)) {
                r->kbd_maybe_down = true;
            }
            err = r->retry_armed ? rf24_core_resend_keyboard(r->core, &head->kbd)
                                 : rf24_core_send_keyboard(r->core, &head->kbd);
        } else {
            err = rf24_core_send_media(r->core, head->media_usage);
        }
        if (err == RF24_OK) {
            uint8_t sent_kind = head->kind;

            if (sent_kind == EVT_KIND_MEDIA) {
                r->media_down = head->media_usage != 0U;
                r->media_lost = false;
            } else {
                r->kbd_maybe_down = kbd_has_key_down(&head->kbd);
            }
            queue_pop(r);
            if (sent_kind == EVT_KIND_KEYBOARD && !queue_has_kind(r, EVT_KIND_KEYBOARD)) {
                r->kbd_pending_delivery = false;
            }
            r->tx_ok++;
            r->consec_fail = 0U;
            r->stall_active = false;
            r->stall_halted = false;
            r->deferred_kbd = false;
            r->deferred_after_stop = false;
            r->link_halted = false;
            r->retry_armed = false;
            r->reconnect_pending = false;
            r->reconnect_paused = false;
            r->reconnect_backoff_ms = 0UL;
            r->last_activity_ms = now_ms;
            r->ka_tier = 0U;
            pull_ka_earlier(r, now_ms + RF24_RUNNER_KA_AFTER_REPORT_MS);
            continue;
        }
        if (err == RF24_ERR_TX_NO_ACK) {
            r->tx_retries++;
            if (!r->stall_active) {
                r->stall_active = true;
                r->stall_start_ms = now_ms;
            }
            r->retry_armed = true;
            r->next_tx_ms = now_ms + RF24_RUNNER_RETRY_MS;
            record_no_ack_fail(r, now_ms);
            return err;
        }
        if (is_transient_send_err(err)) {
            if (r->has_latest_kbd && r->kbd_pending_delivery) {
                rf24_queued_evt_t evt;

                if (r->q_len > 1U) {
                    r->queue_drops += (uint32_t)(r->q_len - 1U);
                }
                if (!r->stall_active) {
                    r->stall_active = true;
                    r->stall_start_ms = now_ms;
                }
                note_media_drop(r);
                r->q_head = 0U;
                r->q_len = 0U;
                memset(&evt, 0, sizeof(evt));
                evt.kind = EVT_KIND_KEYBOARD;
                evt.kbd = r->latest_kbd;
                queue_push(r, &evt);
                r->retry_armed = true;
                r->next_tx_ms = now_ms + RF24_RUNNER_RETRY_MS;
            } else {
                if (r->q_len > 0U) {
                    r->queue_drops += (uint32_t)r->q_len;
                }
                clear_pending_reports(r);
            }
            return err;
        }
        r->queue_drops += (uint32_t)r->q_len;
        clear_pending_reports(r);
        r->reconnect_pending = false;
        if (err == RF24_ERR_UNCONFIRMED ||
            err == RF24_ERR_COUNTER_EXHAUSTED ||
            err == RF24_ERR_NOT_PAIRED) {
            r->link_halted = true;
        }
        return err;
    }

    if (r->q_len == 0U && !r->reconnect_pending && !r->reconnect_paused &&
        !r->link_halted && unifying_link_ready(r->core) &&
        time_reached(now_ms, r->next_ka_ms)) {
        uint8_t tier = tier_for_idle((uint32_t)(now_ms - r->last_activity_ms));
        uint16_t rx_ms = rx_ms_for_tier(tier);
        uint32_t poll_ms = poll_ms_for_tier(tier);
        bool release = r->media_lost;

        if (release) {
            err = rf24_core_send_media(r->core, 0U);
            if (err == RF24_OK) {
                r->media_down = false;
                r->media_lost = false;
            }
        } else {
            if (tier != r->ka_tier) {
                err = rf24_core_set_keepalive(r->core, rx_ms);
                if (err == RF24_OK) {
                    r->ka_tier = tier;
                }
            }
            if (err == RF24_OK) {
                err = rf24_core_send_keepalive(r->core, rx_ms);
            }
        }
        r->next_ka_ms = now_ms + poll_ms;
        if (err == RF24_OK) {
            if (!release) {
                r->ka_sent++;
                if (r->core->hal.store_prepare != NULL && !r->kbd_maybe_down && !r->media_down &&
                    (uint32_t)(now_ms - r->last_activity_ms) >= RF24_RUNNER_PREPARE_IDLE_MS) {
                    (void)r->core->hal.store_prepare(r->core->hal.ctx);
                }
            }
            r->consec_fail = 0U;
        } else if (err == RF24_ERR_TX_NO_ACK) {
            r->next_ka_ms = now_ms + RF24_RUNNER_RETRY_MS;
            record_no_ack_fail(r, now_ms);
        } else if (err == RF24_ERR_UNCONFIRMED ||
                   err == RF24_ERR_COUNTER_EXHAUSTED ||
                   err == RF24_ERR_NOT_PAIRED) {
            r->link_halted = true;
        }
        return err;
    }

    return RF24_OK;
}

bool rf24_runner_next_wake_ms(const rf24_runner_t *r, uint32_t now_ms, uint32_t *out_wait_ms) {
    uint32_t best = 0UL;
    bool have = false;

    if (r == NULL || r->core == NULL || out_wait_ms == NULL) {
        return false;
    }
    if (!r->active || r->sleeping) {
        return false;
    }
    if (rf24_core_is_pairing(r->core)) {
        *out_wait_ms = 10UL;
        return true;
    }
    if (r->q_len > 0U) {
        uint32_t w = r->retry_armed ? time_until_clamped(now_ms, r->next_tx_ms) : 1UL;
        best = w;
        have = true;
        if (r->stall_active) {
            uint32_t drop_w = time_until_clamped(now_ms, r->stall_start_ms + RF24_RUNNER_DROP_AFTER_MS);
            if (drop_w < best) {
                best = drop_w;
            }
        }
    }
    if (r->reconnect_pending && unifying_link_ready(r->core)) {
        uint32_t w = time_until_clamped(now_ms, r->next_reconnect_ms);
        if (!have || w < best) {
            best = w;
            have = true;
        }
    }
    if (r->q_len == 0U && !r->reconnect_pending && !r->reconnect_paused &&
        !r->link_halted && unifying_link_ready(r->core)) {
        uint32_t w = time_until_clamped(now_ms, r->next_ka_ms);
        if (!have || w < best) {
            best = w;
            have = true;
        }
    }
    if (have) {
        *out_wait_ms = best;
    }
    return have;
}

bool rf24_runner_take_caps(rf24_runner_t *r, bool *on) {
#if RF24_RECEIVER_OLD
    (void)r;
    (void)on;
    return false;
#else
    if (r == NULL || r->core == NULL || on == NULL || !r->core->unifying.led_valid) {
        return false;
    }
    if (r->caps_sent && r->caps_last == r->core->unifying.led_caps) {
        return false;
    }
    r->caps_sent = true;
    r->caps_last = r->core->unifying.led_caps;
    *on = r->caps_last;
    return true;
#endif
}

bool rf24_runner_led_step(rf24_runner_t *r,
                          uint32_t now_ms,
                          bool *out_led_on,
                          uint32_t *out_wait_ms) {
    bool pairing;

    if (out_led_on != NULL) {
        *out_led_on = false;
    }
    if (out_wait_ms != NULL) {
        *out_wait_ms = 0UL;
    }
    if (r == NULL || r->core == NULL) {
        return false;
    }
    if (!r->active || r->sleeping) {
        r->led_pattern = RF24_LED_OFF;
        r->led_on = false;
        return false;
    }

    pairing = rf24_core_is_pairing(r->core);
    if (pairing && r->led_pattern != RF24_LED_PAIRING) {
        led_start(r, RF24_LED_PAIRING, now_ms);
    } else if (!pairing && r->led_pattern == RF24_LED_PAIRING) {
        led_start(r, RF24_LED_OFF, now_ms);
    }

    if (r->led_pattern != RF24_LED_OFF && time_reached(now_ms, r->led_deadline_ms)) {
        switch (r->led_pattern) {
        case RF24_LED_PAIRING:
            r->led_on = !r->led_on;
            r->led_deadline_ms = now_ms + (r->led_on ? RF24_LED_PAIR_ON_MS : RF24_LED_PAIR_OFF_MS);
            break;
        case RF24_LED_CONNECTED:
            led_start(r, RF24_LED_OFF, now_ms);
            break;
        case RF24_LED_PAIR_FAIL:
            if (r->led_phase >= 4U) {
                led_start(r, RF24_LED_OFF, now_ms);
            } else {
                r->led_phase++;
                r->led_on = ((r->led_phase & 1U) == 0U);
                r->led_deadline_ms = now_ms + (r->led_on ? RF24_LED_FAIL_ON_MS : RF24_LED_FAIL_OFF_MS);
            }
            break;
        case RF24_LED_UNPAIRED:
            if (r->led_phase >= 2U) {
                led_start(r, RF24_LED_OFF, now_ms);
            } else {
                r->led_phase++;
                r->led_on = ((r->led_phase & 1U) == 0U);
                r->led_deadline_ms = now_ms + (r->led_on ? RF24_LED_UNPAIR_ON_MS : RF24_LED_UNPAIR_OFF_MS);
            }
            break;
        case RF24_LED_OFF:
        default:
            led_start(r, RF24_LED_OFF, now_ms);
            break;
        }
    }

    if (out_led_on != NULL) {
        *out_led_on = r->led_on;
    }
    if (r->led_pattern == RF24_LED_OFF) {
        return false;
    }
    if (out_wait_ms != NULL) {
        *out_wait_ms = time_until_clamped(now_ms, r->led_deadline_ms);
    }
    return true;
}
