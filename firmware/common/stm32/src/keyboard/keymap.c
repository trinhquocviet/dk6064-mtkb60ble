#include "keyboard/keymap_internal.h"
#include <string.h>

static void km_clear_per_key_state(keymap_state_t *st) {
    uint8_t r;
    uint8_t c;
    uint8_t i;

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        st->prev_mat[r] = 0U;
        st->phys_prev[r] = 0U;
        st->vmat[r] = 0U;
        st->tap_used[r] = 0U;
        st->hold_active[r] = 0U;
        st->hold_other_seen[r] = 0U;
        st->th_nested_down[r] = 0U;
        st->combo_raw_prev[r] = 0U;
        st->combo_passed[r] = 0U;
        st->combo_suppressed[r] = 0U;
        for (c = 0U; c < MATRIX_COLS; ++c) {
            st->latched_kc[r][c] = KC_NO;
            st->press_ms[r][c] = 0UL;
            st->phys_press_ms[r][c] = 0UL;
            st->press_seq_key[r][c] = 0UL;
        }
    }
    st->th_buf_len = 0U;
    st->th_r = 0U;
    st->th_c = 0U;
    st->th_pending = false;
    st->replay_head = 0U;
    st->replay_count = 0U;
    st->replay_tap_kc = 0U;
    for (i = 0U; i < KEYMAP_MAX_PENDING_TAPS; ++i) {
        st->taps[i].active = false;
        st->taps[i].kc = 0U;
        st->taps[i].mods = 0U;
        st->taps[i].expire_ms = 0UL;
    }
    for (i = 0U; i < NV_COMBO_COUNT; ++i) {
        st->combo_active[i] = false;
        st->combo_just_fired[i] = false;
        memset(st->combo_trig_mask[i], 0, sizeof(st->combo_trig_mask[i]));
    }
    st->combo_pending_exact = -1;
    st->combo_buf_len = 0U;
    st->combo_start_ms = 0UL;
    memset(st->td, 0, sizeof(st->td));
    memset(st->td_just_resolved, 0, sizeof(st->td_just_resolved));
    st->macro_active = false;
    st->macro_releasing_tap = false;
    st->macro_waiting_delay = false;
    st->macro_pos = 0U;
    st->macro_wait_until_ms = 0UL;
    st->macro_mods = 0U;
    memset(st->macro_held, 0, sizeof(st->macro_held));
    st->macro_tap_kc = 0U;
    st->macro_tap_mods = 0U;
    st->alt_repeat_active_kc = 0U;
    st->alt_repeat_held = false;
}

void keymap_state_init(keymap_state_t *st) {
    if (st == 0) {
        return;
    }
    km_clear_per_key_state(st);
    memset(st->swallow, 0, sizeof(st->swallow));
    st->press_seq = 0UL;
    st->base_layer = 0U;
    st->tg_mask = 0U;
    st->last_sent_kc = 0U;
    st->last_sent_mods = 0U;
}

void keymap_state_reset_keys(keymap_state_t *st) {
    if (st == 0) {
        return;
    }
    km_clear_per_key_state(st);
}

uint16_t keymap_resolve_key(const mtkb60ble_nv_config_t *cfg, uint8_t layer_mask, uint8_t r, uint8_t c) {
    int8_t layer;

    if (cfg == 0 || r >= MATRIX_ROWS || c >= MATRIX_COLS) {
        return KC_NO;
    }
    for (layer = (int8_t)(KEYMAP_LAYERS - 1U); layer >= 0; --layer) {
        if ((layer_mask & (uint8_t)(1U << (uint8_t)layer)) != 0U) {
            uint16_t kc = cfg->keymap[(uint8_t)layer][r][c];
            if (kc != KC_TRANSPARENT) {
                return kc;
            }
        }
    }
    return KC_NO;
}

uint16_t km_cfg_tapping_term(const mtkb60ble_nv_config_t *cfg) {
#if ENABLE_VIAL
    return (cfg->qsid_07_tapping_term_ms != 0U) ? cfg->qsid_07_tapping_term_ms : NV_DEFAULT_TAP_TERM;
#else
    (void)cfg;
    return NV_DEFAULT_TAP_TERM;
#endif
}

bool km_cfg_permissive_hold(const mtkb60ble_nv_config_t *cfg) {
#if ENABLE_VIAL
    return ((cfg->qsid_08_taphold_flags & 0x01U) != 0U) || ((cfg->qsid_22_permissive_hold & 0x01U) != 0U);
#else
    (void)cfg;
    return false;
#endif
}

uint8_t km_cfg_taphold_flags(const mtkb60ble_nv_config_t *cfg) {
#if ENABLE_VIAL
    return cfg->qsid_08_taphold_flags;
#else
    (void)cfg;
    return 0U;
#endif
}

static bool km_cfg_nkro_enabled(const mtkb60ble_nv_config_t *cfg) {
    return (cfg->qsid_21_magic & 0x80UL) != 0UL;
}

static uint8_t km_build_layer_mask(const keymap_state_t *st, uint8_t mo_mask) {
    return (uint8_t)((1U << st->base_layer) | st->tg_mask | mo_mask | 1U);
}

uint16_t km_highest_active_layer_bit(uint8_t layer_mask) {
    int8_t l;

    for (l = (int8_t)(KEYMAP_LAYERS - 1U); l >= 0; --l) {
        uint8_t bit = (uint8_t)(1U << (uint8_t)l);
        if ((layer_mask & bit) != 0U) {
            return (uint16_t)bit;
        }
    }
    return 0x0001U;
}

bool km_is_layer_key(uint16_t kc) {
    return (kc >= QK_TO_BASE && kc <= (QK_TO_BASE + 0x1FU))
        || (kc >= QK_DF_BASE && kc <= (QK_DF_BASE + 0x1FU))
        || (kc >= QK_TG_BASE && kc <= (QK_TG_BASE + 0x1FU))
        || (kc >= QK_MO_BASE && kc <= (QK_MO_BASE + 0x1FU));
}

static bool km_is_tap_hold_key(uint16_t kc) {
    return (kc >= QK_MOD_TAP_MIN && kc <= QK_MOD_TAP_MAX)
        || (kc >= QK_LAYER_TAP_MIN && kc <= QK_LAYER_TAP_MAX);
}

static bool km_is_layer_position(const mtkb60ble_nv_config_t *cfg, const keymap_state_t *st, uint8_t r, uint8_t c) {
    uint8_t l;
    bool has_lt = false;
    uint16_t mask = (uint16_t)(1U << c);

    for (l = 0U; l < KEYMAP_LAYERS; ++l) {
        uint16_t kc = cfg->keymap[l][r][c];

        if (km_is_layer_key(kc)) {
            return true;
        }
        if (kc >= QK_LAYER_TAP_MIN && kc <= QK_LAYER_TAP_MAX) {
            has_lt = true;
        }
    }
    return has_lt && ((st->hold_active[r] & mask) != 0U);
}

void keymap_state_swallow_held(keymap_state_t *st, const mtkb60ble_nv_config_t *cfg, const uint16_t mat[MATRIX_ROWS]) {
    uint8_t r;
    uint8_t c;

    if (st == 0 || cfg == 0 || mat == 0) {
        return;
    }
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        for (c = 0U; c < MATRIX_COLS; ++c) {
            uint16_t mask = (uint16_t)(1U << c);

            if ((mat[r] & mask) != 0U && !km_is_layer_position(cfg, st, r, c)) {
                st->swallow[r] |= mask;
            }
        }
    }
}

void km_apply_layer_key_press(keymap_state_t *st, uint16_t kc, uint8_t *mo_mask) {
    uint8_t l = (uint8_t)(kc & 0x1FU);

    if (l >= KEYMAP_LAYERS) {
        return;
    }
    if (kc <= (QK_TO_BASE + 0x1FU)) {
        st->base_layer = l;
        st->tg_mask = 0U;
    } else if (kc <= (QK_MO_BASE + 0x1FU)) {
        if (mo_mask != 0) {
            *mo_mask |= (uint8_t)(1U << l);
        }
    } else if (kc <= (QK_DF_BASE + 0x1FU)) {
        st->base_layer = l;
    } else {
        st->tg_mask ^= (uint8_t)(1U << l);
    }
}

void km_record_action_event(keymap_output_t *out, uint8_t *action_prio, uint16_t kc) {
    if (out == 0 || action_prio == 0) {
        return;
    }
    if (kc == QK_BOOT || kc == QK_CLEAR_EEPROM) {
        if (*action_prio < 2U) {
            out->action_event = kc;
            *action_prio = 2U;
        }
    } else if (kc >= KC_USER_BT_CH1 && kc <= KC_USER_NKRO_TOG) {
        if (kc != KC_USER_RSVD_05 && (kc < KC_USER_MAC_MCTL || kc > KC_USER_MAC_SHOT)) {
            if (*action_prio < 1U) {
                out->action_event = kc;
                *action_prio = 1U;
            }
        }
    }
}

static void km_mo_mask_from_kc(uint16_t kc, uint8_t *mo_mask) {
    if (kc >= QK_MO_BASE && kc <= (QK_MO_BASE + 0x1FU)) {
        uint8_t l = (uint8_t)(kc & 0x1FU);
        if (l < KEYMAP_LAYERS) {
            *mo_mask |= (uint8_t)(1U << l);
        }
    }
}

static uint8_t km_collect_vmat_mo_mask(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t now_ms,
    keymap_state_t *st
) {
    uint8_t r;
    uint8_t c;
    uint8_t i;
    uint8_t mo_mask = 0U;
    uint16_t tapping_term = km_cfg_tapping_term(cfg);

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (st->vmat[r] == 0U) {
            continue;
        }
        for (c = 0U; c < MATRIX_COLS; ++c) {
            uint16_t mask = (uint16_t)(1U << c);
            if ((st->vmat[r] & mask) == 0U) {
                continue;
            }
            if (st->th_pending && r == st->th_r && c == st->th_c) {
                continue;
            }
            uint16_t kc = st->latched_kc[r][c];
            if (kc >= QK_MO_BASE && kc <= (QK_MO_BASE + 0x1FU)) {
                km_mo_mask_from_kc(kc, &mo_mask);
            } else if (kc >= QK_LAYER_TAP_MIN && kc <= QK_LAYER_TAP_MAX) {
                uint8_t l = (uint8_t)((kc >> 8U) & 0x0FU);
                if (((st->hold_active[r] & mask) != 0U)
                 || ((now_ms - st->press_ms[r][c]) >= tapping_term)) {
                    st->hold_active[r] |= mask;
                    st->tap_used[r] |= mask;
                    if (l < KEYMAP_LAYERS) {
                        mo_mask |= (uint8_t)(1U << l);
                    }
                }
            } else if (kc >= QK_MOD_TAP_MIN && kc <= QK_MOD_TAP_MAX) {
                if (((st->hold_active[r] & mask) != 0U)
                 || ((now_ms - st->press_ms[r][c]) >= tapping_term)) {
                    st->hold_active[r] |= mask;
                    st->tap_used[r] |= mask;
                }
            }
        }
    }
    for (i = 0U; i < NV_COMBO_COUNT; ++i) {
        if (st->combo_active[i]) {
            km_mo_mask_from_kc(cfg->combos[i].output, &mo_mask);
        }
    }
    for (i = 0U; i < NV_TAP_DANCE_COUNT; ++i) {
        if (st->td[i].active && st->td[i].resolved_kc != KC_NO) {
            km_mo_mask_from_kc(st->td[i].resolved_kc, &mo_mask);
        }
    }
    return mo_mask;
}

void km_release_vmat_key(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t now_ms,
    keymap_state_t *st,
    uint8_t r,
    uint8_t c
) {
    uint16_t mask = (uint16_t)(1U << c);
    uint16_t kc = st->latched_kc[r][c];
    uint16_t tapping_term = km_cfg_tapping_term(cfg);
    bool retro_tapping = (km_cfg_taphold_flags(cfg) & 0x08U) != 0U;

    if ((st->vmat[r] & mask) == 0U) {
        return;
    }
    if (km_is_tap_hold_key(kc)) {
        bool timed_out = (now_ms - st->press_ms[r][c]) >= tapping_term;
        bool active_hold = ((st->hold_active[r] & mask) != 0U) || timed_out;
        bool retro_ok = retro_tapping && ((st->hold_other_seen[r] & mask) == 0U);
        if (!active_hold || retro_ok) {
            km_queue_tap(st, (uint16_t)(kc & 0xFFU), 0U, now_ms);
        }
    } else if (kc >= QK_TAP_DANCE_MIN && kc <= QK_TAP_DANCE_MAX) {
        uint8_t slot = (uint8_t)(kc - QK_TAP_DANCE_MIN);
        st->td[slot].pressed = false;
        st->td[slot].interrupted_wait_rel = false;
        if (st->td[slot].resolved_kc != KC_NO) {
            st->td[slot].active = false;
            st->td[slot].resolved_kc = KC_NO;
        }
    } else if (kc == QK_ALT_REPEAT || kc == QK_REPEAT) {
        st->alt_repeat_held = false;
        st->alt_repeat_active_kc = KC_NO;
    }
    st->vmat[r] &= (uint16_t)~mask;
    st->latched_kc[r][c] = KC_NO;
    st->press_seq_key[r][c] = 0UL;
    st->tap_used[r] &= (uint16_t)~mask;
    st->hold_active[r] &= (uint16_t)~mask;
    st->hold_other_seen[r] &= (uint16_t)~mask;
}

static bool km_latch_new_key_into_vmat(
    const mtkb60ble_nv_config_t *cfg,
    uint8_t layer_mask,
    uint8_t r,
    uint8_t c,
    uint32_t press_ts,
    const uint16_t mat[MATRIX_ROWS],
    keymap_state_t *st,
    keymap_output_t *out,
    uint8_t *mo_mask,
    uint8_t *action_prio
) {
    uint16_t mask = (uint16_t)(1U << c);
    uint16_t kc = keymap_resolve_key(cfg, layer_mask, r, c);

    km_mark_other_vmat_keys_seen(st, r, c);
    st->vmat[r] |= mask;
    st->latched_kc[r][c] = kc;
    st->press_ms[r][c] = press_ts;
    st->press_seq_key[r][c] = ++st->press_seq;
    st->tap_used[r] &= (uint16_t)~mask;
    st->hold_active[r] &= (uint16_t)~mask;
    st->hold_other_seen[r] &= (uint16_t)~mask;

    if (km_is_layer_key(kc)) {
        km_apply_layer_key_press(st, kc, mo_mask);
        return false;
    }
    if (km_is_tap_hold_key(kc) && (st->replay_count > 0U || ((mat[r] & mask) != 0U))) {
        km_start_th_pending(st, r, c);
        return true;
    }
    if (kc >= QK_MACRO_MIN && kc <= QK_MACRO_MAX) {
        km_macro_start(cfg, st, (uint8_t)(kc - QK_MACRO_MIN));
        return false;
    }
#if ENABLE_VIAL
    if (kc >= QK_TAP_DANCE_MIN && kc <= QK_TAP_DANCE_MAX) {
        uint8_t slot = (uint8_t)(kc - QK_TAP_DANCE_MIN);
        keymap_td_runtime_t *rt = &st->td[slot];
        if (!rt->active) {
            rt->active = true;
            rt->pressed = true;
            rt->interrupted_wait_rel = false;
            rt->count = 1U;
            rt->r = r;
            rt->c = c;
            rt->resolved_kc = KC_NO;
            rt->start_ms = press_ts;
        } else if (!rt->pressed && rt->resolved_kc == KC_NO) {
            rt->pressed = true;
            rt->count++;
            rt->r = r;
            rt->c = c;
            rt->start_ms = press_ts;
        }
        return false;
    }
#endif
    if (kc == QK_ALT_REPEAT) {
        uint16_t alt_kc = km_resolve_alt_repeat(cfg, st);
        st->alt_repeat_held = true;
        st->alt_repeat_active_kc = alt_kc;
        if (alt_kc != KC_NO) {
            km_record_last_sent(st, alt_kc, st->last_sent_mods);
        }
        return false;
    }
    if (kc == QK_REPEAT) {
        st->alt_repeat_held = true;
        st->alt_repeat_active_kc = st->last_sent_kc;
        return false;
    }
    km_record_action_event(out, action_prio, kc);
    return false;
}

void keymap_process_matrix(
    const mtkb60ble_nv_config_t *cfg,
    const uint16_t mat_raw[MATRIX_ROWS],
    uint32_t now_ms,
    keymap_state_t *st,
    keymap_output_t *out
) {
    uint8_t r;
    uint8_t c;
    uint8_t i;
    uint8_t step;
    uint8_t key_count = 0U;
    uint8_t mo_mask;
    uint8_t layer_mask;
    uint8_t action_prio = 0U;
    uint8_t base_mods;
    uint8_t ko_suppress = 0U;
    uint8_t ko_add_mods = 0U;
    uint16_t mat_in[MATRIX_ROWS];
    uint16_t mat[MATRIX_ROWS];
    uint16_t phys_press[MATRIX_ROWS];
    uint16_t phys_rel[MATRIX_ROWS];
    uint16_t handled[MATRIX_ROWS];
    uint32_t best_cons_seq = 0UL;
    uint32_t best_sys_seq = 0UL;

    if (cfg == 0 || st == 0 || out == 0) {
        return;
    }
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        st->swallow[r] &= mat_raw[r];
        mat_in[r] = (uint16_t)(mat_raw[r] & (uint16_t)(~st->swallow[r]));
    }
    km_clear_output(out, km_cfg_nkro_enabled(cfg));
    mo_mask = km_collect_vmat_mo_mask(cfg, now_ms, st);
    layer_mask = km_build_layer_mask(st, mo_mask);
    km_combo_pre_process(cfg, mat_in, now_ms, layer_mask, st, out, mat);

    for (i = 0U; i < NV_COMBO_COUNT; ++i) {
        if (st->combo_just_fired[i]) {
            km_record_action_event(out, &action_prio, cfg->combos[i].output);
        }
    }

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        phys_press[r] = (uint16_t)(mat[r] & (uint16_t)(~st->phys_prev[r]));
        phys_rel[r] = (uint16_t)((uint16_t)(~mat[r]) & st->phys_prev[r]);
        st->phys_prev[r] = mat[r];
        handled[r] = 0U;
        if (phys_press[r] != 0U || phys_rel[r] != 0U) {
            out->progress_tick = true;
            for (c = 0U; c < MATRIX_COLS; ++c) {
                uint16_t mask = (uint16_t)(1U << c);
                if ((phys_press[r] & mask) != 0U) {
                    st->phys_press_ms[r][c] = now_ms;
                }
            }
        }
    }

    if (st->replay_count > 0U) {
        km_enqueue_phys_edges_to_replay(st, phys_press, phys_rel, now_ms);
    } else if (st->th_pending) {
        bool th_rel = (phys_rel[st->th_r] & (uint16_t)(1U << st->th_c)) != 0U;
        bool nested_completed = false;
        keymap_ev_t ev;

        for (r = 0U; r < MATRIX_ROWS; ++r) {
            for (c = 0U; c < MATRIX_COLS; ++c) {
                uint16_t mask = (uint16_t)(1U << c);
                if (r == st->th_r && c == st->th_c) {
                    continue;
                }
                if ((phys_rel[r] & mask) != 0U) {
                    ev.type = KEYMAP_EV_RELEASE;
                    ev.r = r;
                    ev.c = c;
                    ev.kc = 0U;
                    ev.ts_ms = now_ms;
                    km_feed_th_event(cfg, st, &ev, &th_rel, &nested_completed);
                }
            }
        }
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            for (c = 0U; c < MATRIX_COLS; ++c) {
                uint16_t mask = (uint16_t)(1U << c);
                if (r == st->th_r && c == st->th_c) {
                    continue;
                }
                if ((phys_press[r] & mask) != 0U) {
                    ev.type = KEYMAP_EV_PRESS;
                    ev.r = r;
                    ev.c = c;
                    ev.kc = 0U;
                    ev.ts_ms = now_ms;
                    km_feed_th_event(cfg, st, &ev, &th_rel, &nested_completed);
                }
            }
        }
        km_evaluate_th_decision(cfg, now_ms, now_ms, st, th_rel, nested_completed, false);
    } else if (km_td_has_other_pending(st, phys_press)) {
        km_td_interrupt_all_pending(cfg, now_ms, st);
        km_enqueue_phys_edges_to_replay(st, phys_press, phys_rel, now_ms);
    } else {
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            if (phys_rel[r] == 0U) {
                continue;
            }
            for (c = 0U; c < MATRIX_COLS; ++c) {
                uint16_t mask = (uint16_t)(1U << c);
                if ((phys_rel[r] & mask) != 0U) {
                    km_release_vmat_key(cfg, now_ms, st, r, c);
                }
            }
        }
        mo_mask = km_collect_vmat_mo_mask(cfg, now_ms, st);
        layer_mask = km_build_layer_mask(st, mo_mask);

        for (r = 0U; r < MATRIX_ROWS; ++r) {
            if (phys_press[r] == 0U) {
                continue;
            }
            for (c = 0U; c < MATRIX_COLS; ++c) {
                uint16_t mask = (uint16_t)(1U << c);
                if ((phys_press[r] & mask) != 0U) {
                    uint16_t kc = keymap_resolve_key(cfg, layer_mask, r, c);
                    if (km_is_layer_key(kc)) {
                        (void)km_latch_new_key_into_vmat(
                            cfg, layer_mask, r, c, st->phys_press_ms[r][c],
                            mat, st, out, &mo_mask, &action_prio
                        );
                        handled[r] |= mask;
                        layer_mask = km_build_layer_mask(st, mo_mask);
                    }
                }
            }
        }

        for (r = 0U; r < MATRIX_ROWS; ++r) {
            if (phys_press[r] == 0U) {
                continue;
            }
            for (c = 0U; c < MATRIX_COLS; ++c) {
                uint16_t mask = (uint16_t)(1U << c);
                if (((phys_press[r] & mask) != 0U) && ((handled[r] & mask) == 0U)) {
                    if (st->th_pending) {
                        keymap_ev_t ev = { KEYMAP_EV_PRESS, r, c, 0U, now_ms };
                        bool unused_rel = false;
                        bool unused_nest = false;
                        km_feed_th_event(cfg, st, &ev, &unused_rel, &unused_nest);
                    } else {
                        (void)km_latch_new_key_into_vmat(
                            cfg, layer_mask, r, c, st->phys_press_ms[r][c],
                            mat, st, out, &mo_mask, &action_prio
                        );
                    }
                }
            }
        }
    }

    for (step = 0U; step < KEYMAP_REPLAY_MAX; ++step) {
        if (st->th_pending && st->replay_count > 0U) {
            bool th_rel = false;
            bool nested_completed = false;
            uint8_t drain;
            uint32_t last_ts = now_ms;

            for (drain = 0U; drain < KEYMAP_REPLAY_MAX && st->th_pending && st->replay_count > 0U; ++drain) {
                keymap_ev_t head_ev;
                if (!km_replay_peek_head(st, &head_ev)) {
                    break;
                }
                if (head_ev.type == KEYMAP_EV_TAP_PRESS || head_ev.type == KEYMAP_EV_TAP_RELEASE) {
                    break;
                }
                (void)km_replay_pop(st, &head_ev);
                last_ts = head_ev.ts_ms;
                km_feed_th_event(cfg, st, &head_ev, &th_rel, &nested_completed);
                km_evaluate_th_decision(cfg, last_ts, now_ms, st, th_rel, nested_completed, true);
                if (st->th_pending) {
                    th_rel = false;
                    nested_completed = false;
                }
            }
            if (st->th_pending) {
                km_evaluate_th_decision(cfg, now_ms, now_ms, st, false, false, true);
                if (st->th_pending) {
                    break;
                }
            }
        }

        if (!st->th_pending && st->replay_count > 0U) {
            keymap_ev_t ev;
            mo_mask = km_collect_vmat_mo_mask(cfg, now_ms, st);
            layer_mask = km_build_layer_mask(st, mo_mask);
            if (!km_replay_pop(st, &ev)) {
                break;
            }
            out->progress_tick = true;
            if (ev.type == KEYMAP_EV_TAP_PRESS) {
                st->replay_tap_kc = ev.kc;
                km_record_action_event(out, &action_prio, ev.kc);
                km_record_last_sent(st, ev.kc, out->mods);
                break;
            }
            if (ev.type == KEYMAP_EV_TAP_RELEASE) {
                st->replay_tap_kc = 0U;
                break;
            }
            if (ev.type == KEYMAP_EV_RELEASE) {
                km_release_vmat_key(cfg, ev.ts_ms, st, ev.r, ev.c);
                break;
            }
            if (!km_latch_new_key_into_vmat(
                cfg, layer_mask, ev.r, ev.c, st->phys_press_ms[ev.r][ev.c],
                mat, st, out, &mo_mask, &action_prio
            )) {
                break;
            }
        } else {
            break;
        }
    }

    km_td_tick_slots(cfg, now_ms, st, out, &action_prio);
    km_macro_advance(cfg, now_ms, st, out);
    mo_mask = km_collect_vmat_mo_mask(cfg, now_ms, st);
    layer_mask = km_build_layer_mask(st, mo_mask);

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (st->vmat[r] == 0U) {
            continue;
        }
        for (c = 0U; c < MATRIX_COLS; ++c) {
            uint16_t mask = (uint16_t)(1U << c);
            if ((st->vmat[r] & mask) != 0U) {
                uint16_t kc = st->latched_kc[r][c];
                if (kc >= QK_MOD_TAP_MIN && kc <= QK_MOD_TAP_MAX) {
                    if ((st->hold_active[r] & mask) != 0U) {
                        out->mods |= km_mod5_to_hid_mask((uint8_t)(kc >> 8U));
                    }
                } else {
                    km_emit_kc_mods(kc, out);
                }
            }
        }
    }
    for (i = 0U; i < NV_COMBO_COUNT; ++i) {
        if (st->combo_active[i]) {
            km_emit_kc_mods(cfg->combos[i].output, out);
        }
    }
    for (i = 0U; i < NV_TAP_DANCE_COUNT; ++i) {
        if (st->td[i].active && st->td[i].resolved_kc != KC_NO) {
            km_emit_kc_mods(st->td[i].resolved_kc, out);
        }
    }
    if (st->alt_repeat_held && st->alt_repeat_active_kc != KC_NO) {
        km_emit_kc_mods(st->alt_repeat_active_kc, out);
    }
    if (st->replay_tap_kc != 0U) {
        km_emit_kc_mods(st->replay_tap_kc, out);
    }

    for (i = 0U; i < KEYMAP_MAX_PENDING_TAPS; ++i) {
        if (st->taps[i].active) {
            if ((int32_t)(now_ms - st->taps[i].expire_ms) >= 0) {
                st->taps[i].active = false;
                out->progress_tick = true;
            } else {
                out->mods |= st->taps[i].mods;
                km_emit_kc_mods(st->taps[i].kc, out);
            }
        }
    }

    base_mods = out->mods;

    if (st->macro_active) {
        out->mods |= st->macro_mods | st->macro_tap_mods;
    }

    if (st->replay_tap_kc != 0U) {
        km_emit_kc_body(
            cfg, layer_mask, base_mods, st->replay_tap_kc, st->press_seq + 1UL,
            out, &key_count, &best_cons_seq, &best_sys_seq, &ko_suppress, &ko_add_mods
        );
    }

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (st->vmat[r] == 0U) {
            continue;
        }
        for (c = 0U; c < MATRIX_COLS; ++c) {
            uint16_t mask = (uint16_t)(1U << c);
            if ((st->vmat[r] & mask) != 0U) {
                uint16_t kc = st->latched_kc[r][c];
                uint32_t seq = st->press_seq_key[r][c];

                km_emit_kc_body(
                    cfg, layer_mask, base_mods, kc, seq,
                    out, &key_count, &best_cons_seq, &best_sys_seq, &ko_suppress, &ko_add_mods
                );
                if (((st->prev_mat[r] & mask) == 0U) && kc != KC_NO && !km_is_tap_hold_key(kc) && !km_is_layer_key(kc)
                 && !(kc >= QK_TAP_DANCE_MIN && kc <= QK_TAP_DANCE_MAX)
                 && !(kc >= QK_MACRO_MIN && kc <= QK_MACRO_MAX)) {
                    km_record_last_sent(st, kc, base_mods);
                }
            }
        }
    }

    for (i = 0U; i < NV_COMBO_COUNT; ++i) {
        if (st->combo_active[i]) {
            km_emit_kc_body(
                cfg, layer_mask, base_mods, cfg->combos[i].output, st->press_seq + 1UL,
                out, &key_count, &best_cons_seq, &best_sys_seq, &ko_suppress, &ko_add_mods
            );
        }
    }
    for (i = 0U; i < NV_TAP_DANCE_COUNT; ++i) {
        if (st->td[i].active && st->td[i].resolved_kc != KC_NO) {
            km_emit_kc_body(
                cfg, layer_mask, base_mods, st->td[i].resolved_kc, st->press_seq + 1UL,
                out, &key_count, &best_cons_seq, &best_sys_seq, &ko_suppress, &ko_add_mods
            );
        }
    }
    if (st->alt_repeat_held && st->alt_repeat_active_kc != KC_NO) {
        km_emit_kc_body(
            cfg, layer_mask, base_mods, st->alt_repeat_active_kc, st->press_seq + 1UL,
            out, &key_count, &best_cons_seq, &best_sys_seq, &ko_suppress, &ko_add_mods
        );
    }

    for (i = 0U; i < KEYMAP_MAX_PENDING_TAPS; ++i) {
        if (st->taps[i].active) {
            km_emit_kc_body(
                cfg, layer_mask, base_mods, st->taps[i].kc, st->press_seq + 1UL,
                out, &key_count, &best_cons_seq, &best_sys_seq, &ko_suppress, &ko_add_mods
            );
        }
    }

    if (st->macro_active) {
        for (i = 0U; i < KEYMAP_MACRO_HELD_MAX; ++i) {
            if (st->macro_held[i] != 0U) {
                km_add_hid_key(out, st->macro_held[i], &key_count);
            }
        }
        if (st->macro_tap_kc != 0U) {
            km_emit_kc_body(
                cfg, layer_mask, (uint8_t)(base_mods | st->macro_mods | st->macro_tap_mods),
                st->macro_tap_kc, st->press_seq + 1UL,
                out, &key_count, &best_cons_seq, &best_sys_seq, &ko_suppress, &ko_add_mods
            );
        }
    }

    out->mods = (uint8_t)((out->mods & (uint8_t)~ko_suppress) | ko_add_mods);

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        st->prev_mat[r] = st->vmat[r];
    }
}

bool keymap_has_pending_work(const keymap_state_t *st) {
    uint8_t i;

    if (st == 0) {
        return false;
    }
    if (st->th_pending || st->replay_count > 0U || st->replay_tap_kc != 0U
     || st->combo_buf_len > 0U || st->macro_active) {
        return true;
    }
    for (i = 0U; i < KEYMAP_MAX_PENDING_TAPS; ++i) {
        if (st->taps[i].active) {
            return true;
        }
    }
    for (i = 0U; i < NV_TAP_DANCE_COUNT; ++i) {
        if (st->td[i].active && st->td[i].resolved_kc == KC_NO) {
            return true;
        }
    }
    return false;
}

bool keymap_check_unlock_combo(const uint16_t mat[MATRIX_ROWS]) {
    bool space_down = (mat[SPACE_ROW] & (uint16_t)SPACE_COLS_MASK) != 0U;
    bool key_u_down = (mat[KEY_U_ROW] & (uint16_t)(1U << KEY_U_COL)) != 0U;

    return space_down && key_u_down;
}

void keymap_get_unlock_wake_masks(uint8_t *row_mask, uint16_t *col_mask) {
    if (row_mask != 0) {
        *row_mask = (uint8_t)((1U << SPACE_ROW) | (1U << KEY_U_ROW));
    }
    if (col_mask != 0) {
        *col_mask = (uint16_t)(SPACE_COLS_MASK | (1U << KEY_U_COL));
    }
}

bool keymap_unlock_wake_held(const uint16_t mat[MATRIX_ROWS]) {
    uint8_t rm = 0U;
    uint16_t cm = 0U;
    uint8_t r;

    keymap_get_unlock_wake_masks(&rm, &cm);
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if ((rm & (uint8_t)(1U << r)) != 0U && (mat[r] & cm) != 0U) {
            return true;
        }
    }
    return false;
}

bool keymap_find_key_pos(const mtkb60ble_nv_config_t *cfg, uint16_t kc, uint8_t *out_r, uint8_t *out_c) {
    uint8_t l;
    uint8_t r;
    uint8_t c;

    if (cfg == 0) {
        return false;
    }
    for (l = 0U; l < KEYMAP_LAYERS; ++l) {
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            for (c = 0U; c < MATRIX_COLS; ++c) {
                if (cfg->keymap[l][r][c] == kc) {
                    if (out_r != 0) {
                        *out_r = r;
                    }
                    if (out_c != 0) {
                        *out_c = c;
                    }
                    return true;
                }
            }
        }
    }
    return false;
}

bool keymap_kc_physically_held(const mtkb60ble_nv_config_t *cfg, const uint16_t mat[MATRIX_ROWS], uint16_t kc) {
    uint8_t l;
    uint8_t r;
    uint8_t c;

    if (cfg == 0 || mat == 0) {
        return false;
    }
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (mat[r] == 0U) {
            continue;
        }
        for (c = 0U; c < MATRIX_COLS; ++c) {
            if ((mat[r] & (uint16_t)(1U << c)) == 0U) {
                continue;
            }
            for (l = 0U; l < KEYMAP_LAYERS; ++l) {
                if (cfg->keymap[l][r][c] == kc) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool keymap_boot_hold_step(keymap_boot_hold_t *h, bool pressed_edge, bool held, uint32_t now_ms) {
    if (h == 0) {
        return false;
    }
    if (!held) {
        h->state = 0U;
        return false;
    }
    if (pressed_edge && h->state == 0U) {
        h->state = 1U;
        h->start_ms = now_ms;
    }
    if (h->state == 1U && (now_ms - h->start_ms) >= KEYMAP_BOOT_HOLD_MS) {
        h->state = 2U;
        return true;
    }
    return false;
}

void keymap_boot_hold_cancel(keymap_boot_hold_t *h) {
    if (h != 0) {
        h->state = 0U;
    }
}

bool keymap_boot_hold_armed(const keymap_boot_hold_t *h) {
    return h != 0 && h->state == 1U;
}
