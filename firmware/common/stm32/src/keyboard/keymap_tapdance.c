#include "keyboard/keymap_internal.h"

bool km_td_has_other_pending(const keymap_state_t *st, const uint16_t phys_press[MATRIX_ROWS]) {
    uint8_t s;
    uint8_t r;
    bool any_other_press = false;

    for (s = 0U; s < NV_TAP_DANCE_COUNT; ++s) {
        const keymap_td_runtime_t *rt = &st->td[s];
        if (!rt->active || rt->resolved_kc != KC_NO) {
            continue;
        }
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            uint16_t p = phys_press[r];
            if (r == rt->r) {
                p &= (uint16_t)~(uint16_t)(1U << rt->c);
            }
            if (p != 0U) {
                any_other_press = true;
                break;
            }
        }
        if (any_other_press) {
            return true;
        }
    }
    return false;
}

static void km_td_push_replay_tap(const mtkb60ble_nv_config_t *cfg, keymap_state_t *st, uint16_t kc, uint32_t now_ms) {
    if (kc == KC_NO) {
        return;
    }
    if (kc >= QK_MACRO_MIN && kc <= QK_MACRO_MAX) {
        km_macro_start(cfg, st, (uint8_t)(kc - QK_MACRO_MIN));
        return;
    }
    km_replay_push(st, KEYMAP_EV_TAP_PRESS, 0U, 0U, kc, now_ms);
    km_replay_push(st, KEYMAP_EV_TAP_RELEASE, 0U, 0U, kc, now_ms);
}

void km_td_interrupt_all_pending(const mtkb60ble_nv_config_t *cfg, uint32_t now_ms, keymap_state_t *st) {
    uint8_t s;

    for (s = 0U; s < NV_TAP_DANCE_COUNT; ++s) {
        keymap_td_runtime_t *rt = &st->td[s];
        const vial_tap_dance_t *td_cfg = &cfg->tap_dances[s];
        if (!rt->active || rt->resolved_kc != KC_NO) {
            continue;
        }
        if (rt->count >= 2U) {
            if (td_cfg->on_double_tap != KC_NO) {
                km_td_push_replay_tap(cfg, st, td_cfg->on_double_tap, now_ms);
            } else {
                km_td_push_replay_tap(cfg, st, td_cfg->on_tap, now_ms);
                km_td_push_replay_tap(cfg, st, td_cfg->on_tap, now_ms);
            }
        } else {
            km_td_push_replay_tap(cfg, st, td_cfg->on_tap, now_ms);
        }
        rt->interrupted_wait_rel = rt->pressed;
        rt->active = false;
        rt->resolved_kc = KC_NO;
    }
}

static void km_td_emit_tap_or_double(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t now_ms,
    keymap_state_t *st,
    const vial_tap_dance_t *td_cfg,
    uint8_t count,
    keymap_output_t *out,
    uint8_t *action_prio
) {
    uint16_t kc;
    uint8_t mo_dummy = 0U;

    if (count >= 2U) {
        if (td_cfg->on_double_tap == KC_NO) {
            km_td_push_replay_tap(cfg, st, td_cfg->on_tap, now_ms);
            km_td_push_replay_tap(cfg, st, td_cfg->on_tap, now_ms);
            return;
        }
        kc = td_cfg->on_double_tap;
    } else {
        kc = td_cfg->on_tap;
    }
    if (kc == KC_NO) {
        return;
    }
    if (kc >= QK_MACRO_MIN && kc <= QK_MACRO_MAX) {
        km_macro_start(cfg, st, (uint8_t)(kc - QK_MACRO_MIN));
        return;
    }
    if (km_is_layer_key(kc)) {
        km_apply_layer_key_press(st, kc, &mo_dummy);
        return;
    }
    km_record_action_event(out, action_prio, kc);
    km_queue_tap(st, kc, 0U, now_ms);
}

void km_td_tick_slots(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t now_ms,
    keymap_state_t *st,
    keymap_output_t *out,
    uint8_t *action_prio
) {
    uint8_t slot;
    uint16_t default_term = km_cfg_tapping_term(cfg);

    for (slot = 0U; slot < NV_TAP_DANCE_COUNT; ++slot) {
        keymap_td_runtime_t *rt = &st->td[slot];
        const vial_tap_dance_t *td_cfg = &cfg->tap_dances[slot];
        uint16_t term;

        st->td_just_resolved[slot] = false;
        if (!rt->active || rt->resolved_kc != KC_NO) {
            continue;
        }
        term = td_cfg->tapping_term ? td_cfg->tapping_term : default_term;
        if (!rt->pressed && rt->count >= 2U) {
            km_td_emit_tap_or_double(cfg, now_ms, st, td_cfg, rt->count, out, action_prio);
            rt->active = false;
            out->progress_tick = true;
            continue;
        }
        if (!rt->pressed && rt->count == 1U && td_cfg->on_double_tap == KC_NO && td_cfg->on_tap_hold == KC_NO) {
            km_td_emit_tap_or_double(cfg, now_ms, st, td_cfg, 1U, out, action_prio);
            rt->active = false;
            out->progress_tick = true;
            continue;
        }
        if ((now_ms - rt->start_ms) >= term) {
            if (rt->pressed) {
                uint8_t mo_dummy = 0U;
                if (rt->count >= 2U) {
                    if (td_cfg->on_tap_hold != KC_NO) {
                        rt->resolved_kc = td_cfg->on_tap_hold;
                    } else {
                        if (td_cfg->on_tap != KC_NO) {
                            km_queue_tap(st, td_cfg->on_tap, 0U, now_ms);
                        }
                        rt->resolved_kc = td_cfg->on_hold ? td_cfg->on_hold : td_cfg->on_tap;
                    }
                } else {
                    rt->resolved_kc = td_cfg->on_hold ? td_cfg->on_hold : td_cfg->on_tap;
                }
                if (rt->resolved_kc != KC_NO) {
                    st->td_just_resolved[slot] = true;
                    if (km_is_layer_key(rt->resolved_kc)) {
                        km_apply_layer_key_press(st, rt->resolved_kc, &mo_dummy);
                    } else if (rt->resolved_kc >= QK_MACRO_MIN && rt->resolved_kc <= QK_MACRO_MAX) {
                        km_macro_start(cfg, st, (uint8_t)(rt->resolved_kc - QK_MACRO_MIN));
                    } else {
                        km_record_action_event(out, action_prio, rt->resolved_kc);
                        km_record_last_sent(st, rt->resolved_kc, out->mods);
                    }
                }
            } else {
                km_td_emit_tap_or_double(cfg, now_ms, st, td_cfg, rt->count, out, action_prio);
                rt->active = false;
            }
            out->progress_tick = true;
        }
    }
}
