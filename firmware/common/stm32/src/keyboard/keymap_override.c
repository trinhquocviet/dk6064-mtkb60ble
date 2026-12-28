#include "keyboard/keymap_internal.h"

uint16_t km_resolve_alt_repeat(const mtkb60ble_nv_config_t *cfg, const keymap_state_t *st) {
#if !ENABLE_VIAL
    (void)cfg;
    (void)st;
    return KC_NO;
#else
    uint8_t i;
    uint8_t last_base = (uint8_t)(st->last_sent_kc & 0xFFU);
    uint16_t default_alt = KC_NO;

    for (i = 0U; i < NV_ALT_REPEAT_COUNT; ++i) {
        const vial_alt_repeat_t *e = &cfg->alt_repeats[i];
        uint8_t allowed;
        uint8_t held;
        uint8_t req_emb = 0U;
        uint8_t alt_emb = 0U;
        bool bidi;

        if ((e->options & 0x08U) == 0U || e->alt_keycode == KC_NO) {
            continue;
        }
        if ((e->options & 0x01U) != 0U && default_alt == KC_NO) {
            default_alt = e->alt_keycode;
        }
        if (st->last_sent_kc == KC_NO || e->keycode == KC_NO) {
            continue;
        }
        allowed = e->allowed_mods;
        held = st->last_sent_mods;
        if (e->keycode >= QK_MODS_MIN && e->keycode <= QK_MODS_MAX) {
            req_emb = km_mod5_to_hid_mask((uint8_t)(e->keycode >> 8U));
        }
        if (e->alt_keycode >= QK_MODS_MIN && e->alt_keycode <= QK_MODS_MAX) {
            alt_emb = km_mod5_to_hid_mask((uint8_t)(e->alt_keycode >> 8U));
        }
        if ((e->options & 0x04U) != 0U) {
            allowed = (uint8_t)((allowed & 0x0FU) | (allowed >> 4U));
            held = (uint8_t)((held & 0x0FU) | (held >> 4U));
            req_emb = (uint8_t)((req_emb & 0x0FU) | (req_emb >> 4U));
            alt_emb = (uint8_t)((alt_emb & 0x0FU) | (alt_emb >> 4U));
        }
        if (((held & (uint8_t)~(uint8_t)(allowed | req_emb)) == 0U)
         && (st->last_sent_kc == e->keycode || (e->keycode <= 0x00FFU && last_base == e->keycode))) {
            return e->alt_keycode;
        }
        bidi = (e->options & 0x02U) != 0U;
        if (bidi && ((held & (uint8_t)~(uint8_t)(allowed | alt_emb)) == 0U)
         && (st->last_sent_kc == e->alt_keycode || (e->alt_keycode <= 0x00FFU && last_base == e->alt_keycode))) {
            return e->keycode;
        }
    }
    return default_alt;
#endif
}

#if ENABLE_VIAL
static bool km_ko_mods_match(uint8_t held, uint8_t req, bool one_mod) {
    uint8_t side;
    bool any = false;

    if (req == 0U) {
        return true;
    }
    for (side = 0U; side < 4U; ++side) {
        uint8_t lbit = (uint8_t)(1U << side);
        uint8_t rbit = (uint8_t)(1U << (side + 4U));
        uint8_t pair = (uint8_t)(req & (uint8_t)(lbit | rbit));
        bool ok;

        if (pair == 0U) {
            continue;
        }
        if (pair == (uint8_t)(lbit | rbit)) {
            ok = (held & pair) != 0U;
        } else {
            ok = (held & pair) == pair;
        }
        if (one_mod) {
            if (ok) {
                any = true;
            }
        } else if (!ok) {
            return false;
        }
    }
    return one_mod ? any : true;
}

static bool km_ko_replacement_supported(uint16_t kc) {
    if (kc == 0x0000U || (kc >= 0x0004U && kc <= 0x00C2U) || (kc >= 0x00E0U && kc <= 0x00E7U)) {
        return true;
    }
    if (kc == 0x7C16U || (kc >= 0x7E0AU && kc <= 0x7E10U)) {
        return true;
    }
    if (kc >= 0x0100U && kc <= 0x1FFFU) {
        uint8_t low = (uint8_t)(kc & 0xFFU);
        return (low >= 0x04U && low <= 0xC2U) || (low >= 0xE0U && low <= 0xE7U);
    }
    return false;
}
#endif

uint16_t km_apply_key_override(
    const mtkb60ble_nv_config_t *cfg,
    uint8_t layer_mask,
    uint8_t held_mods,
    uint16_t kc,
    uint8_t *suppress_out,
    uint8_t *add_mods_out
) {
#if !ENABLE_VIAL
    (void)cfg;
    (void)layer_mask;
    (void)held_mods;
    (void)suppress_out;
    (void)add_mods_out;
    return kc;
#else
    uint8_t i;
    uint16_t top_layer_bit = km_highest_active_layer_bit(layer_mask);

    for (i = 0U; i < NV_KEY_OVERRIDE_COUNT; ++i) {
        const vial_key_override_t *ko = &cfg->key_overrides[i];
        bool one_mod;

        if ((ko->options & 0x80U) == 0U || ko->trigger == KC_NO || !km_ko_replacement_supported(ko->replacement)) {
            continue;
        }
        if (ko->trigger != kc) {
            continue;
        }
        if ((ko->layers & top_layer_bit) == 0U) {
            continue;
        }
        if ((held_mods & ko->negative_mod_mask) != 0U) {
            continue;
        }
        one_mod = (ko->options & 0x08U) != 0U;
        if (!km_ko_mods_match(held_mods, ko->trigger_mods, one_mod)) {
            continue;
        }
        *suppress_out |= ko->suppressed_mods;
        if (ko->replacement >= QK_MODS_MIN && ko->replacement <= QK_MODS_MAX) {
            *add_mods_out |= km_qk_mods_hid_mask(ko->replacement);
        } else if (ko->replacement >= KC_LCTRL && ko->replacement <= KC_RGUI) {
            *add_mods_out |= (uint8_t)(1U << (ko->replacement - KC_LCTRL));
        }
        return ko->replacement;
    }
    return kc;
#endif
}
