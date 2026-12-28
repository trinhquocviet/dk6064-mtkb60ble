#include "keyboard/keymap_internal.h"

void km_replay_push(keymap_state_t *st, uint8_t type, uint8_t r, uint8_t c, uint16_t kc, uint32_t ts_ms) {
    uint8_t tail;

    if (st->replay_count >= KEYMAP_REPLAY_MAX) {
        return;
    }
    tail = (uint8_t)((st->replay_head + st->replay_count) % KEYMAP_REPLAY_MAX);
    st->replay[tail].type = type;
    st->replay[tail].r = r;
    st->replay[tail].c = c;
    st->replay[tail].kc = kc;
    st->replay[tail].ts_ms = ts_ms;
    st->replay_count++;
}

static void km_replay_push_front(keymap_state_t *st, uint8_t type, uint8_t r, uint8_t c, uint16_t kc, uint32_t ts_ms) {
    if (st->replay_count >= KEYMAP_REPLAY_MAX) {
        return;
    }
    st->replay_head = (uint8_t)((st->replay_head + KEYMAP_REPLAY_MAX - 1U) % KEYMAP_REPLAY_MAX);
    st->replay[st->replay_head].type = type;
    st->replay[st->replay_head].r = r;
    st->replay[st->replay_head].c = c;
    st->replay[st->replay_head].kc = kc;
    st->replay[st->replay_head].ts_ms = ts_ms;
    st->replay_count++;
}

bool km_replay_peek_head(const keymap_state_t *st, keymap_ev_t *ev) {
    if (st->replay_count == 0U) {
        return false;
    }
    *ev = st->replay[st->replay_head];
    return true;
}

bool km_replay_pop(keymap_state_t *st, keymap_ev_t *ev) {
    if (st->replay_count == 0U) {
        return false;
    }
    *ev = st->replay[st->replay_head];
    st->replay_head = (uint8_t)((st->replay_head + 1U) % KEYMAP_REPLAY_MAX);
    st->replay_count--;
    return true;
}

static void km_th_buf_push(keymap_state_t *st, uint8_t type, uint8_t r, uint8_t c, uint32_t ts_ms) {
    if (st->th_buf_len >= KEYMAP_TH_BUF_MAX) {
        return;
    }
    st->th_buf[st->th_buf_len].type = type;
    st->th_buf[st->th_buf_len].r = r;
    st->th_buf[st->th_buf_len].c = c;
    st->th_buf[st->th_buf_len].kc = 0U;
    st->th_buf[st->th_buf_len].ts_ms = ts_ms;
    st->th_buf_len++;
}

void km_start_th_pending(keymap_state_t *st, uint8_t r, uint8_t c) {
    uint8_t i;

    st->th_pending = true;
    st->th_r = r;
    st->th_c = c;
    st->th_buf_len = 0U;
    for (i = 0U; i < MATRIX_ROWS; ++i) {
        st->th_nested_down[i] = 0U;
    }
}

void km_mark_other_vmat_keys_seen(keymap_state_t *st, uint8_t skip_r, uint8_t skip_c) {
    uint8_t vr;
    uint16_t skip_mask = (uint16_t)(1U << skip_c);

    for (vr = 0U; vr < MATRIX_ROWS; ++vr) {
        uint16_t active = st->vmat[vr];
        if (vr == skip_r) {
            active &= (uint16_t)~skip_mask;
        }
        st->hold_other_seen[vr] |= active;
    }
}

void km_enqueue_phys_edges_to_replay(
    keymap_state_t *st,
    const uint16_t phys_press[MATRIX_ROWS],
    const uint16_t phys_rel[MATRIX_ROWS],
    uint32_t now_ms
) {
    uint8_t r;
    uint8_t c;

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        for (c = 0U; c < MATRIX_COLS; ++c) {
            uint16_t mask = (uint16_t)(1U << c);
            if ((phys_rel[r] & mask) != 0U) {
                km_replay_push(st, KEYMAP_EV_RELEASE, r, c, 0U, now_ms);
            }
            if ((phys_press[r] & mask) != 0U) {
                km_replay_push(st, KEYMAP_EV_PRESS, r, c, 0U, now_ms);
            }
        }
    }
}

void km_feed_th_event(
    const mtkb60ble_nv_config_t *cfg,
    keymap_state_t *st,
    const keymap_ev_t *ev,
    bool *th_rel,
    bool *nested_completed
) {
    uint8_t tr = st->th_r;
    uint8_t tc = st->th_c;
    uint16_t tmask = (uint16_t)(1U << tc);
    uint16_t mask = (uint16_t)(1U << ev->c);

    if (ev->r == tr && ev->c == tc) {
        if (ev->type == KEYMAP_EV_RELEASE) {
            *th_rel = true;
        }
        return;
    }
    if (ev->type == KEYMAP_EV_RELEASE) {
        if ((st->vmat[ev->r] & mask) != 0U) {
            km_release_vmat_key(cfg, ev->ts_ms, st, ev->r, ev->c);
        } else {
            if ((st->th_nested_down[ev->r] & mask) != 0U) {
                *nested_completed = true;
                st->th_nested_down[ev->r] &= (uint16_t)~mask;
            }
            km_th_buf_push(st, KEYMAP_EV_RELEASE, ev->r, ev->c, ev->ts_ms);
        }
    } else if (ev->type == KEYMAP_EV_PRESS) {
        st->hold_other_seen[tr] |= tmask;
        st->th_nested_down[ev->r] |= mask;
        km_th_buf_push(st, KEYMAP_EV_PRESS, ev->r, ev->c, ev->ts_ms);
    }
}

void km_evaluate_th_decision(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t eval_ms,
    uint32_t now_ms,
    keymap_state_t *st,
    bool th_rel,
    bool nested_completed,
    bool replay_prepend
) {
    uint8_t tr = st->th_r;
    uint8_t tc = st->th_c;
    uint16_t tmask = (uint16_t)(1U << tc);
    uint16_t tkc = st->latched_kc[tr][tc];
    uint16_t tapping_term = km_cfg_tapping_term(cfg);
    bool permissive_hold = km_cfg_permissive_hold(cfg);
    uint8_t th_flags = km_cfg_taphold_flags(cfg);
    bool retro_tapping = (th_flags & 0x08U) != 0U;
    bool timed_out = (eval_ms - st->press_ms[tr][tc]) >= tapping_term;
    bool retro_ok = retro_tapping && ((st->hold_other_seen[tr] & tmask) == 0U);
    bool force_full = st->th_buf_len >= KEYMAP_TH_BUF_MAX;
    bool hold_win = (permissive_hold && nested_completed)
                 || (timed_out && !(th_rel && retro_ok))
                 || (force_full && ((th_flags & 0x04U) != 0U));
    bool tap_win = (!hold_win) && (th_rel || force_full);
    int8_t i;
    uint8_t r;

    if (!hold_win && !tap_win) {
        return;
    }
    st->th_pending = false;

    if (hold_win) {
        st->hold_active[tr] |= tmask;
        st->tap_used[tr] |= tmask;
        if (replay_prepend) {
            if (th_rel) {
                km_replay_push_front(st, KEYMAP_EV_RELEASE, tr, tc, 0U, eval_ms);
            }
            for (i = (int8_t)st->th_buf_len - 1; i >= 0; --i) {
                km_replay_push_front(
                    st,
                    st->th_buf[i].type,
                    st->th_buf[i].r,
                    st->th_buf[i].c,
                    0U,
                    st->th_buf[i].ts_ms
                );
            }
            if (th_rel && st->replay_count == 1U) {
                keymap_ev_t drop_ev;
                (void)km_replay_pop(st, &drop_ev);
                km_release_vmat_key(cfg, eval_ms, st, tr, tc);
            }
        } else {
            for (i = 0; i < (int8_t)st->th_buf_len; ++i) {
                km_replay_push(
                    st,
                    st->th_buf[i].type,
                    st->th_buf[i].r,
                    st->th_buf[i].c,
                    0U,
                    st->th_buf[i].ts_ms
                );
            }
            if (th_rel) {
                if (st->replay_count > 0U) {
                    km_replay_push(st, KEYMAP_EV_RELEASE, tr, tc, 0U, eval_ms);
                } else {
                    km_release_vmat_key(cfg, eval_ms, st, tr, tc);
                }
            }
        }
    } else {
        st->vmat[tr] &= (uint16_t)~tmask;
        st->latched_kc[tr][tc] = KC_NO;
        st->press_seq_key[tr][tc] = 0UL;
        st->tap_used[tr] &= (uint16_t)~tmask;
        st->hold_active[tr] &= (uint16_t)~tmask;
        st->hold_other_seen[tr] &= (uint16_t)~tmask;
        if (st->th_buf_len == 0U && st->replay_count == 0U) {
            km_queue_tap(st, (uint16_t)(tkc & 0xFFU), 0U, now_ms);
        } else if (replay_prepend) {
            for (i = (int8_t)st->th_buf_len - 1; i >= 0; --i) {
                km_replay_push_front(
                    st,
                    st->th_buf[i].type,
                    st->th_buf[i].r,
                    st->th_buf[i].c,
                    0U,
                    st->th_buf[i].ts_ms
                );
            }
            km_replay_push_front(st, KEYMAP_EV_TAP_RELEASE, 0U, 0U, (uint16_t)(tkc & 0xFFU), eval_ms);
            km_replay_push_front(st, KEYMAP_EV_TAP_PRESS, 0U, 0U, (uint16_t)(tkc & 0xFFU), eval_ms);
        } else {
            km_replay_push(st, KEYMAP_EV_TAP_PRESS, 0U, 0U, (uint16_t)(tkc & 0xFFU), eval_ms);
            km_replay_push(st, KEYMAP_EV_TAP_RELEASE, 0U, 0U, (uint16_t)(tkc & 0xFFU), eval_ms);
            for (i = 0; i < (int8_t)st->th_buf_len; ++i) {
                km_replay_push(
                    st,
                    st->th_buf[i].type,
                    st->th_buf[i].r,
                    st->th_buf[i].c,
                    0U,
                    st->th_buf[i].ts_ms
                );
            }
        }
    }

    st->th_buf_len = 0U;
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        st->th_nested_down[r] = 0U;
    }
}
