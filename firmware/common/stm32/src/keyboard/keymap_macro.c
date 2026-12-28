#include "keyboard/keymap_internal.h"
#include <string.h>

static bool km_macro_find_start(const mtkb60ble_nv_config_t *cfg, uint8_t id, uint16_t *start_out) {
    uint16_t i;
    uint8_t zeros = 0U;

    if (id >= NV_MACRO_COUNT) {
        return false;
    }
    if (id == 0U) {
        *start_out = 0U;
        return cfg->macro_buf[0] != 0U;
    }
    for (i = 0U; i < NV_MACRO_BUF_SIZE; ++i) {
        if (cfg->macro_buf[i] == 0U) {
            zeros++;
            if (zeros == id) {
                if ((i + 1U) < NV_MACRO_BUF_SIZE && cfg->macro_buf[i + 1U] != 0U) {
                    *start_out = (uint16_t)(i + 1U);
                    return true;
                }
                return false;
            }
        }
    }
    return false;
}

static bool km_macro_validate_kc16(uint16_t kc16, uint8_t *mods_out, uint16_t *emit_kc_out) {
    *mods_out = 0U;
    *emit_kc_out = KC_NO;

    if (kc16 >= 0x0004U && kc16 <= 0x00A4U) {
        *emit_kc_out = kc16;
        return true;
    }
    if (kc16 >= KC_LCTRL && kc16 <= KC_RGUI) {
        *mods_out = (uint8_t)(1U << (kc16 - KC_LCTRL));
        *emit_kc_out = kc16;
        return true;
    }
    if ((kc16 >= 0x00A5U && kc16 <= 0x00C2U)
     || (kc16 >= KC_USER_MAC_MCTL && kc16 <= KC_USER_MAC_SHOT)) {
        *emit_kc_out = kc16;
        return true;
    }
    if (kc16 >= QK_MODS_MIN && kc16 <= QK_MODS_MAX) {
        uint8_t base = (uint8_t)(kc16 & 0xFFU);
        if ((base >= 0x04U && base <= 0xA4U) || (base >= 0xE0U && base <= 0xE7U)) {
            *mods_out = km_mod5_to_hid_mask((uint8_t)(kc16 >> 8U));
            if (base >= 0xE0U && base <= 0xE7U) {
                *mods_out |= (uint8_t)(1U << (base - KC_LCTRL));
            }
            *emit_kc_out = kc16;
            return true;
        }
    }
    return false;
}

static void km_macro_hold_key(keymap_state_t *st, uint8_t kc, uint8_t mods) {
    uint8_t i;

    st->macro_mods |= mods;
    if (kc >= KC_LCTRL && kc <= KC_RGUI) {
        st->macro_mods |= (uint8_t)(1U << (kc - KC_LCTRL));
        return;
    }
    if (kc < 0x04U || kc > 0xA4U) {
        return;
    }
    for (i = 0U; i < KEYMAP_MACRO_HELD_MAX; ++i) {
        if (st->macro_held[i] == kc) {
            return;
        }
    }
    for (i = 0U; i < KEYMAP_MACRO_HELD_MAX; ++i) {
        if (st->macro_held[i] == 0U) {
            st->macro_held[i] = kc;
            return;
        }
    }
}

static void km_macro_release_key(keymap_state_t *st, uint8_t kc, uint8_t mods) {
    uint8_t i;

    st->macro_mods &= (uint8_t)~mods;
    if (kc >= KC_LCTRL && kc <= KC_RGUI) {
        st->macro_mods &= (uint8_t)~(uint8_t)(1U << (kc - KC_LCTRL));
        return;
    }
    for (i = 0U; i < KEYMAP_MACRO_HELD_MAX; ++i) {
        if (st->macro_held[i] == kc) {
            st->macro_held[i] = 0U;
        }
    }
}

static void km_macro_stop(keymap_state_t *st) {
    st->macro_active = false;
    st->macro_releasing_tap = false;
    st->macro_waiting_delay = false;
    st->macro_tap_kc = 0U;
    st->macro_tap_mods = 0U;
    st->macro_mods = 0U;
    memset(st->macro_held, 0, sizeof(st->macro_held));
}

void km_macro_start(const mtkb60ble_nv_config_t *cfg, keymap_state_t *st, uint8_t id) {
    uint16_t start_pos = 0U;

    km_macro_stop(st);
    if (km_macro_find_start(cfg, id, &start_pos)) {
        st->macro_active = true;
        st->macro_pos = start_pos;
    }
}

void km_macro_advance(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t now_ms,
    keymap_state_t *st,
    keymap_output_t *out
) {
    uint8_t iter;

    for (iter = 0U; iter < 8U && st->macro_active; ++iter) {
        uint8_t op;

        if (st->macro_releasing_tap) {
            bool cont_delay;
            if ((int32_t)(now_ms - st->macro_wait_until_ms) < 0) {
                return;
            }
            st->macro_releasing_tap = false;
            st->macro_tap_kc = 0U;
            st->macro_tap_mods = 0U;
            out->progress_tick = true;
            cont_delay = (st->macro_pos >= NV_MACRO_BUF_SIZE)
                      || (cfg->macro_buf[st->macro_pos] == 0U)
                      || (cfg->macro_buf[st->macro_pos] == 0x01U
                       && (st->macro_pos + 1U) < NV_MACRO_BUF_SIZE
                       && cfg->macro_buf[st->macro_pos + 1U] == 0x04U);
            if (cont_delay) {
                continue;
            }
            return;
        }
        if (st->macro_waiting_delay) {
            if ((int32_t)(now_ms - st->macro_wait_until_ms) < 0) {
                return;
            }
            st->macro_waiting_delay = false;
            out->progress_tick = true;
            continue;
        }
        if (st->macro_pos >= NV_MACRO_BUF_SIZE) {
            km_macro_stop(st);
            out->progress_tick = true;
            return;
        }
        op = cfg->macro_buf[st->macro_pos];
        if (op == 0U) {
            km_macro_stop(st);
            out->progress_tick = true;
            return;
        }
        if (op == 0x01U) {
            uint8_t sub;

            if ((st->macro_pos + 1U) >= NV_MACRO_BUF_SIZE) {
                km_macro_stop(st);
                return;
            }
            sub = cfg->macro_buf[st->macro_pos + 1U];
            if (sub >= 0x01U && sub <= 0x03U) {
                uint8_t kc8;
                uint8_t m8 = 0U;
                uint16_t emit16 = 0U;

                if ((st->macro_pos + 2U) >= NV_MACRO_BUF_SIZE) {
                    km_macro_stop(st);
                    return;
                }
                kc8 = cfg->macro_buf[st->macro_pos + 2U];
                st->macro_pos = (uint16_t)(st->macro_pos + 3U);
                if (kc8 == 0U) {
                    km_macro_stop(st);
                    return;
                }
                if (!km_macro_validate_kc16((uint16_t)kc8, &m8, &emit16)) {
                    out->progress_tick = true;
                    continue;
                }
                if (sub == 0x01U) {
                    st->macro_tap_kc = emit16;
                    st->macro_tap_mods = m8;
                    st->macro_releasing_tap = true;
                    st->macro_wait_until_ms = now_ms + KEYMAP_TAP_HOLD_MS;
                    km_record_last_sent(st, emit16, (uint8_t)(st->macro_mods | m8));
                    out->progress_tick = true;
                    return;
                }
                if (sub == 0x02U) {
                    km_macro_hold_key(st, kc8, 0U);
                    km_record_last_sent(st, emit16, st->macro_mods);
                } else {
                    km_macro_release_key(st, kc8, 0U);
                }
                out->progress_tick = true;
            } else if (sub == 0x04U) {
                uint8_t b0;
                uint8_t b1;
                uint32_t dms;

                if ((st->macro_pos + 3U) >= NV_MACRO_BUF_SIZE) {
                    km_macro_stop(st);
                    return;
                }
                b0 = cfg->macro_buf[st->macro_pos + 2U];
                b1 = cfg->macro_buf[st->macro_pos + 3U];
                st->macro_pos = (uint16_t)(st->macro_pos + 4U);
                if (b0 == 0U || b1 == 0U) {
                    km_macro_stop(st);
                    return;
                }
                dms = (uint32_t)(b0 - 1U) + ((uint32_t)(b1 - 1U) * 255UL);
                st->macro_waiting_delay = true;
                st->macro_wait_until_ms = now_ms + dms;
                out->progress_tick = true;
                if (dms > 0UL) {
                    return;
                }
            } else if (sub >= 0x05U && sub <= 0x07U) {
                uint8_t lo;
                uint8_t hi;
                uint16_t kc16;
                uint8_t mods16 = 0U;
                uint16_t emit16 = 0U;

                if ((st->macro_pos + 3U) >= NV_MACRO_BUF_SIZE) {
                    km_macro_stop(st);
                    return;
                }
                lo = cfg->macro_buf[st->macro_pos + 2U];
                hi = cfg->macro_buf[st->macro_pos + 3U];
                st->macro_pos = (uint16_t)(st->macro_pos + 4U);
                if (lo == 0U || hi == 0U) {
                    km_macro_stop(st);
                    return;
                }
                kc16 = (uint16_t)lo | (uint16_t)((uint16_t)hi << 8U);
                if (kc16 > 0xFF00U) {
                    kc16 = (uint16_t)((kc16 & 0xFFU) << 8U);
                }
                if (!km_macro_validate_kc16(kc16, &mods16, &emit16)) {
                    out->progress_tick = true;
                    continue;
                }
                if (sub == 0x05U) {
                    st->macro_tap_kc = emit16;
                    st->macro_tap_mods = mods16;
                    st->macro_releasing_tap = true;
                    st->macro_wait_until_ms = now_ms + KEYMAP_TAP_HOLD_MS;
                    km_record_last_sent(st, emit16, (uint8_t)(st->macro_mods | mods16));
                    out->progress_tick = true;
                    return;
                }
                if (sub == 0x06U) {
                    km_macro_hold_key(st, (uint8_t)(emit16 & 0xFFU), mods16);
                    km_record_last_sent(st, emit16, st->macro_mods);
                } else {
                    km_macro_release_key(st, (uint8_t)(emit16 & 0xFFU), mods16);
                }
                out->progress_tick = true;
            } else {
                km_macro_stop(st);
                return;
            }
        } else {
            uint8_t kc8 = 0U;
            uint8_t m8 = 0U;

            st->macro_pos++;
            if (km_ascii_to_hid(op, &kc8, &m8)) {
                st->macro_tap_kc = (uint16_t)kc8;
                st->macro_tap_mods = m8;
                st->macro_releasing_tap = true;
                st->macro_wait_until_ms = now_ms + KEYMAP_TAP_HOLD_MS;
                km_record_last_sent(st, (uint16_t)kc8, (uint8_t)(st->macro_mods | m8));
                out->progress_tick = true;
                return;
            }
        }
    }
}
