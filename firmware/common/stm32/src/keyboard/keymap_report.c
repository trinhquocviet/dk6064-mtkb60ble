#include "keyboard/keymap_internal.h"

void km_add_hid_key(keymap_output_t *out, uint8_t kc, uint8_t *key_count) {
    uint8_t i;

    if (kc < 0x04U || kc > 0xA4U) {
        return;
    }
    if (kc < (KEYMAP_NKRO_BYTES * 8U)) {
        out->nkro_bits[kc >> 3U] |= (uint8_t)(1U << (kc & 7U));
    }
    for (i = 0U; i < *key_count && i < 6U; ++i) {
        if (out->keys[i] == kc) {
            return;
        }
    }
    if (*key_count < 6U) {
        out->keys[*key_count] = kc;
        (*key_count)++;
    } else if (*key_count == 6U) {
        for (i = 0U; i < 6U; ++i) {
            out->keys[i] = 0x01U;
        }
        *key_count = 7U;
    }
}

void km_record_last_sent(keymap_state_t *st, uint16_t kc, uint8_t mods) {
    if (kc == KC_NO || kc == QK_ALT_REPEAT || kc == QK_REPEAT) {
        return;
    }
    if (kc >= KC_LCTRL && kc <= KC_RGUI) {
        return;
    }
    st->last_sent_kc = kc;
    st->last_sent_mods = mods;
}

void km_queue_tap(keymap_state_t *st, uint16_t kc, uint8_t mods, uint32_t now_ms) {
    uint8_t i;
    uint8_t oldest = 0U;

    if (kc == 0U) {
        return;
    }
    km_record_last_sent(st, kc, mods);
    for (i = 0U; i < KEYMAP_MAX_PENDING_TAPS; ++i) {
        if (!st->taps[i].active) {
            st->taps[i].kc = kc;
            st->taps[i].mods = mods;
            st->taps[i].expire_ms = now_ms + KEYMAP_TAP_HOLD_MS;
            st->taps[i].active = true;
            return;
        }
        if ((int32_t)(st->taps[i].expire_ms - st->taps[oldest].expire_ms) < 0) {
            oldest = i;
        }
    }
    st->taps[oldest].kc = kc;
    st->taps[oldest].mods = mods;
    st->taps[oldest].expire_ms = now_ms + KEYMAP_TAP_HOLD_MS;
    st->taps[oldest].active = true;
}

void km_clear_output(keymap_output_t *out, bool nkro_active) {
    uint8_t i;

    out->mods = 0U;
    for (i = 0U; i < 6U; ++i) {
        out->keys[i] = 0U;
    }
    for (i = 0U; i < KEYMAP_NKRO_BYTES; ++i) {
        out->nkro_bits[i] = 0U;
    }
    out->consumer_usage = 0U;
    out->system_usage = 0U;
    out->action_event = 0U;
    out->nkro_active = nkro_active;
    out->progress_tick = false;
}

void km_emit_kc_mods(uint16_t kc, keymap_output_t *out) {
    if (kc >= KC_LCTRL && kc <= KC_RGUI) {
        out->mods |= (uint8_t)(1U << (kc - KC_LCTRL));
    } else if (kc >= QK_MODS_MIN && kc <= QK_MODS_MAX) {
        out->mods |= km_qk_mods_hid_mask(kc);
    } else if (kc == KC_USER_MAC_LOCK) {
        out->mods |= 0x09U;
    } else if (kc == KC_USER_MAC_SHOT) {
        out->mods |= 0x0AU;
    }
}

void km_emit_kc_body(
    const mtkb60ble_nv_config_t *cfg,
    uint8_t layer_mask,
    uint8_t base_mods,
    uint16_t kc,
    uint32_t seq,
    keymap_output_t *out,
    uint8_t *key_count,
    uint32_t *best_cons_seq,
    uint32_t *best_sys_seq,
    uint8_t *ko_suppress,
    uint8_t *ko_add_mods
) {
    kc = km_apply_key_override(cfg, layer_mask, base_mods, kc, ko_suppress, ko_add_mods);
    if (kc >= QK_MODS_MIN && kc <= QK_MODS_MAX && (kc & 0xFFU) >= 0xA5U && (kc & 0xFFU) <= 0xC2U) {
        kc &= 0x00FFU;
    }
    if (kc >= 0x0004U && kc <= 0x00A4U) {
        km_add_hid_key(out, (uint8_t)kc, key_count);
    } else if (kc >= 0x00A5U && kc <= 0x00A7U) {
        if (seq >= *best_sys_seq) {
            out->system_usage = km_system_qmk_to_hid((uint8_t)kc);
            *best_sys_seq = seq;
        }
    } else if (kc >= 0x00A8U && kc <= 0x00C2U) {
        if (seq >= *best_cons_seq) {
            out->consumer_usage = km_consumer_qmk_to_hid((uint8_t)kc);
            *best_cons_seq = seq;
        }
    } else if (kc >= QK_MODS_MIN && kc <= QK_MODS_MAX) {
        uint8_t low = (uint8_t)(kc & 0xFFU);
        if (low >= 0x04U && low <= 0xA4U) {
            km_add_hid_key(out, low, key_count);
        }
    } else if (kc == QK_GRAVE_ESC) {
        bool want_grave = (out->mods & 0xAAU) != 0U;
        uint8_t grave_esc = ENABLE_VIAL ? cfg->qsid_01_grave_esc : 0U;
        bool force_esc = (((out->mods & 0x44U) != 0U) && ((grave_esc & 0x01U) != 0U))
                      || (((out->mods & 0x11U) != 0U) && ((grave_esc & 0x02U) != 0U))
                      || (((out->mods & 0x88U) != 0U) && ((grave_esc & 0x04U) != 0U))
                      || (((out->mods & 0x22U) != 0U) && ((grave_esc & 0x08U) != 0U));
        km_add_hid_key(out, (want_grave && !force_esc) ? (uint8_t)KC_GRAVE : (uint8_t)KC_ESC, key_count);
    } else if (kc == KC_USER_MAC_DND) {
        if (seq >= *best_sys_seq) {
            out->system_usage = 0x009BU;
            *best_sys_seq = seq;
        }
    } else if (kc == KC_USER_MAC_MCTL || kc == KC_USER_MAC_LPAD
            || kc == KC_USER_MAC_SPOT || kc == KC_USER_MAC_DICT) {
        uint16_t usage = 0x00CFU;
        if (kc == KC_USER_MAC_MCTL) {
            usage = 0x029FU;
        } else if (kc == KC_USER_MAC_LPAD) {
            usage = 0x02A0U;
        } else if (kc == KC_USER_MAC_SPOT) {
            usage = 0x0221U;
        }
        if (seq >= *best_cons_seq) {
            out->consumer_usage = usage;
            *best_cons_seq = seq;
        }
    } else if (kc == KC_USER_MAC_LOCK) {
        km_add_hid_key(out, 0x14U, key_count);
    } else if (kc == KC_USER_MAC_SHOT) {
        km_add_hid_key(out, 0x21U, key_count);
    }
}
