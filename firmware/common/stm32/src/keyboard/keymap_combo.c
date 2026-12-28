#include "keyboard/keymap_internal.h"
#include <string.h>

#if ENABLE_VIAL
static bool km_combo_is_valid(const vial_combo_t *cmb) {
    uint8_t i;
    uint8_t cnt = 0U;

    if (cmb->output == KC_NO) {
        return false;
    }
    for (i = 0U; i < 4U; ++i) {
        if (cmb->keys[i] != KC_NO) {
            cnt++;
        }
    }
    return cnt >= 2U;
}

static bool km_combo_any_configured(const mtkb60ble_nv_config_t *cfg) {
    uint8_t i;

    for (i = 0U; i < NV_COMBO_COUNT; ++i) {
        if (km_combo_is_valid(&cfg->combos[i])) {
            return true;
        }
    }
    return false;
}

static uint8_t km_combo_key_count(const vial_combo_t *cmb) {
    uint8_t i;
    uint8_t cnt = 0U;

    for (i = 0U; i < 4U; ++i) {
        if (cmb->keys[i] != KC_NO) {
            cnt++;
        }
    }
    return cnt;
}

static bool km_combo_contains_kc(const vial_combo_t *cmb, uint16_t kc) {
    uint8_t i;

    for (i = 0U; i < 4U; ++i) {
        if (cmb->keys[i] == kc && kc != KC_NO) {
            return true;
        }
    }
    return false;
}

static bool km_combo_buf_is_distinct_subset(const vial_combo_t *cmb, const keymap_combo_entry_t *buf, uint8_t len) {
    uint8_t i;
    uint8_t j;

    for (i = 0U; i < len; ++i) {
        if (!km_combo_contains_kc(cmb, buf[i].kc)) {
            return false;
        }
        for (j = 0U; j < i; ++j) {
            if (buf[i].kc == buf[j].kc) {
                return false;
            }
        }
    }
    return true;
}

static void km_combo_fire_pending_match(
    const mtkb60ble_nv_config_t *cfg,
    keymap_state_t *st,
    keymap_output_t *out,
    uint8_t mci,
    uint8_t match_len,
    bool keep_as_active,
    uint32_t now_ms,
    const uint16_t mat_raw[MATRIX_ROWS]
) {
    uint8_t i;
    uint8_t mo_dummy = 0U;
    uint16_t out_kc = cfg->combos[mci].output;

    memset(st->combo_trig_mask[mci], 0, sizeof(st->combo_trig_mask[mci]));
    for (i = 0U; i < match_len; ++i) {
        uint8_t r = st->combo_buf[i].r;
        uint8_t c = st->combo_buf[i].c;
        uint16_t mask = (uint16_t)(1U << c);
        if (keep_as_active) {
            st->combo_trig_mask[mci][r] |= mask;
        } else if ((mat_raw[r] & mask) != 0U) {
            st->combo_suppressed[r] |= mask;
        }
    }
    if (match_len < st->combo_buf_len) {
        uint8_t rem = (uint8_t)(st->combo_buf_len - match_len);
        memmove(&st->combo_buf[0], &st->combo_buf[match_len], rem * sizeof(st->combo_buf[0]));
        st->combo_buf_len = rem;
    } else {
        st->combo_buf_len = 0U;
    }
    st->combo_pending_exact = -1;
    out->progress_tick = true;

    if (keep_as_active) {
        st->combo_active[mci] = true;
        st->combo_just_fired[mci] = true;
        if (km_is_layer_key(out_kc)) {
            km_apply_layer_key_press(st, out_kc, &mo_dummy);
        } else if (out_kc >= QK_MACRO_MIN && out_kc <= QK_MACRO_MAX) {
            km_macro_start(cfg, st, (uint8_t)(out_kc - QK_MACRO_MIN));
        } else {
            km_record_last_sent(st, out_kc, out->mods);
        }
    } else {
        if (km_is_layer_key(out_kc)) {
            km_apply_layer_key_press(st, out_kc, &mo_dummy);
        } else if (out_kc >= QK_MACRO_MIN && out_kc <= QK_MACRO_MAX) {
            km_macro_start(cfg, st, (uint8_t)(out_kc - QK_MACRO_MIN));
        } else {
            km_queue_tap(st, out_kc, 0U, now_ms);
        }
        st->combo_just_fired[mci] = true;
    }
}

static void km_flush_combo_buf(keymap_state_t *st, uint32_t now_ms, const uint16_t mat_raw[MATRIX_ROWS]) {
    uint8_t i;

    for (i = 0U; i < st->combo_buf_len; ++i) {
        uint8_t r = st->combo_buf[i].r;
        uint8_t c = st->combo_buf[i].c;
        uint16_t mask = (uint16_t)(1U << c);
        bool still_held = !st->combo_buf[i].released && ((mat_raw[r] & mask) != 0U);

        km_replay_push(st, KEYMAP_EV_PRESS, r, c, 0U, st->combo_buf[i].ts_ms);
        if (still_held) {
            st->combo_passed[r] |= mask;
            st->phys_prev[r] |= mask;
        } else {
            km_replay_push(st, KEYMAP_EV_RELEASE, r, c, 0U, now_ms);
        }
    }
    st->combo_buf_len = 0U;
    st->combo_pending_exact = -1;
}
#endif

void km_combo_pre_process(
    const mtkb60ble_nv_config_t *cfg,
    const uint16_t mat_raw[MATRIX_ROWS],
    uint32_t now_ms,
    uint8_t cur_layer,
    keymap_state_t *st,
    keymap_output_t *out,
    uint16_t mat_work[MATRIX_ROWS]
) {
    uint8_t r;
    uint8_t ci;
#if ENABLE_VIAL
    uint8_t c;
    uint8_t i;
    uint16_t term = cfg->qsid_02_combo_term_ms ? cfg->qsid_02_combo_term_ms : 50U;
    bool has_combos = km_combo_any_configured(cfg);
    uint16_t raw_press[MATRIX_ROWS];
    uint16_t raw_rel[MATRIX_ROWS];
#else
    bool has_combos = false;
    (void)cfg;
    (void)now_ms;
    (void)cur_layer;
    (void)out;
#endif

    for (ci = 0U; ci < NV_COMBO_COUNT; ++ci) {
        st->combo_just_fired[ci] = false;
    }

    if (!has_combos) {
        st->combo_buf_len = 0U;
        st->combo_pending_exact = -1;
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            st->combo_raw_prev[r] = mat_raw[r];
            st->combo_passed[r] = 0U;
            st->combo_suppressed[r] = 0U;
        }
        for (ci = 0U; ci < NV_COMBO_COUNT; ++ci) {
            st->combo_active[ci] = false;
        }
        memcpy(mat_work, mat_raw, sizeof(uint16_t) * MATRIX_ROWS);
        return;
    }

#if ENABLE_VIAL

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        raw_press[r] = (uint16_t)(mat_raw[r] & (uint16_t)(~st->combo_raw_prev[r]));
        raw_rel[r] = (uint16_t)((uint16_t)(~mat_raw[r]) & st->combo_raw_prev[r]);
        st->combo_raw_prev[r] = mat_raw[r];
        st->combo_passed[r] &= mat_raw[r];
        st->combo_suppressed[r] &= mat_raw[r];
    }

    for (ci = 0U; ci < NV_COMBO_COUNT; ++ci) {
        if (st->combo_active[ci]) {
            bool all_down = true;
            for (r = 0U; r < MATRIX_ROWS; ++r) {
                if ((mat_raw[r] & st->combo_trig_mask[ci][r]) != st->combo_trig_mask[ci][r]) {
                    all_down = false;
                    break;
                }
            }
            if (!all_down) {
                st->combo_active[ci] = false;
                for (r = 0U; r < MATRIX_ROWS; ++r) {
                    st->combo_suppressed[r] |= (uint16_t)(st->combo_trig_mask[ci][r] & mat_raw[r]);
                    st->combo_trig_mask[ci][r] = 0U;
                }
                out->progress_tick = true;
            }
        }
    }

    for (i = 0U; i < st->combo_buf_len; ++i) {
        uint8_t br = st->combo_buf[i].r;
        uint8_t bc = st->combo_buf[i].c;
        if ((raw_rel[br] & (uint16_t)(1U << bc)) != 0U) {
            st->combo_buf[i].released = true;
            if (st->combo_pending_exact >= 0) {
                uint8_t mci = (uint8_t)st->combo_pending_exact;
                km_combo_fire_pending_match(
                    cfg, st, out, mci, km_combo_key_count(&cfg->combos[mci]), false, now_ms, mat_raw
                );
            } else {
                km_flush_combo_buf(st, now_ms, mat_raw);
                out->progress_tick = true;
            }
            break;
        }
    }

    if (st->combo_buf_len > 0U && ((now_ms - st->combo_start_ms) >= term)) {
        if (st->combo_pending_exact >= 0) {
            uint8_t mci = (uint8_t)st->combo_pending_exact;
            km_combo_fire_pending_match(
                cfg, st, out, mci, km_combo_key_count(&cfg->combos[mci]), true, now_ms, mat_raw
            );
        } else {
            km_flush_combo_buf(st, now_ms, mat_raw);
            out->progress_tick = true;
        }
    }

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        for (c = 0U; c < MATRIX_COLS; ++c) {
            uint16_t mask = (uint16_t)(1U << c);
            uint16_t kc;
            bool in_any_combo = false;

            if ((raw_press[r] & mask) == 0U) {
                continue;
            }
            kc = keymap_resolve_key(cfg, cur_layer, r, c);
            for (ci = 0U; ci < NV_COMBO_COUNT; ++ci) {
                if (km_combo_is_valid(&cfg->combos[ci]) && km_combo_contains_kc(&cfg->combos[ci], kc)) {
                    in_any_combo = true;
                    break;
                }
            }
            if (!in_any_combo) {
                if (st->combo_pending_exact >= 0) {
                    uint8_t mci = (uint8_t)st->combo_pending_exact;
                    km_combo_fire_pending_match(
                        cfg, st, out, mci, km_combo_key_count(&cfg->combos[mci]), true, now_ms, mat_raw
                    );
                } else if (st->combo_buf_len > 0U) {
                    km_flush_combo_buf(st, now_ms, mat_raw);
                }
                st->combo_passed[r] |= mask;
                continue;
            }
            if (st->combo_buf_len == 0U) {
                st->combo_start_ms = now_ms;
            }
            if (st->combo_buf_len < KEYMAP_COMBO_BUF_MAX) {
                st->combo_buf[st->combo_buf_len].r = r;
                st->combo_buf[st->combo_buf_len].c = c;
                st->combo_buf[st->combo_buf_len].kc = kc;
                st->combo_buf[st->combo_buf_len].ts_ms = now_ms;
                st->combo_buf[st->combo_buf_len].released = false;
                st->combo_buf_len++;
            } else {
                km_flush_combo_buf(st, now_ms, mat_raw);
                st->combo_passed[r] |= mask;
            }
        }
    }

    if (st->combo_buf_len >= 2U) {
        bool any_prefix = false;
        bool has_longer_prefix = false;
        int8_t matched_ci = -1;

        for (ci = 0U; ci < NV_COMBO_COUNT; ++ci) {
            const vial_combo_t *cmb = &cfg->combos[ci];
            uint8_t nreq;

            if (!km_combo_is_valid(cmb) || st->combo_active[ci]) {
                continue;
            }
            if (!km_combo_buf_is_distinct_subset(cmb, st->combo_buf, st->combo_buf_len)) {
                continue;
            }
            nreq = km_combo_key_count(cmb);
            any_prefix = true;
            if (st->combo_buf_len == nreq) {
                if (matched_ci < 0) {
                    matched_ci = (int8_t)ci;
                }
            } else if (nreq > st->combo_buf_len) {
                has_longer_prefix = true;
            }
        }
        if (matched_ci >= 0 && !has_longer_prefix) {
            uint8_t mci = (uint8_t)matched_ci;
            km_combo_fire_pending_match(cfg, st, out, mci, st->combo_buf_len, true, now_ms, mat_raw);
        } else if (matched_ci >= 0 && has_longer_prefix) {
            st->combo_pending_exact = matched_ci;
        } else if (!any_prefix) {
            if (st->combo_pending_exact >= 0) {
                uint8_t mci = (uint8_t)st->combo_pending_exact;
                uint8_t mlen = km_combo_key_count(&cfg->combos[mci]);
                km_combo_fire_pending_match(cfg, st, out, mci, mlen, true, now_ms, mat_raw);
            }
            km_flush_combo_buf(st, now_ms, mat_raw);
            out->progress_tick = true;
        }
    }

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        mat_work[r] = (uint16_t)(st->combo_passed[r] & (uint16_t)(~st->combo_suppressed[r]));
    }
#endif
}
