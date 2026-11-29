#include "keyboard/keymap.h"
#include "protocol/ble_bridge.h"
#include <string.h>

/* ---- Default layers ---- */
#define N KC_NO
#define T KC_TRANSPARENT

const dk6064_nv_config_t g_dk6064_defaults = {
    .magic = DK6064_NV_MAGIC,
    .version = DK6064_NV_VERSION,
    .layout_options = 0U,
    .light_stop_ms = 50U,
    .deep_sleep_sec = 300U,
    .ble_wake_ms = 20U,
    .led_flags = LED_FLAGS_DEFAULT,
    .host_mode = 0U,
    .keymap = {
        /* Layer 0: base (matches the live board). ISO keys: (2,12) = NUHS, (3,1) = NUBS. */
        {
            { 0x0029, 0x001E, 0x001F, 0x0020, 0x0021, 0x0022, 0x0023, 0x0024, 0x0025, 0x0026, 0x0027, 0x002D, 0x002E, 0x002A, 0x0035 },
            { 0x002B, 0x0014, 0x001A, 0x0008, 0x0015, 0x0017, 0x001C, 0x0018, 0x000C, 0x0012, 0x0013, 0x002F, 0x0030, 0x0031, 0x0000 },
            { 0x0039, 0x0004, 0x0016, 0x0007, 0x0009, 0x000A, 0x000B, 0x000D, 0x000E, 0x000F, 0x0033, 0x0034, 0x0032, 0x0028, 0x0000 },
            { 0x00E1, 0x0064, 0x001D, 0x001B, 0x0006, 0x0019, 0x0005, 0x0011, 0x0010, 0x0036, 0x0037, 0x0038, 0x0052, 0x0052, 0x004C },
            { 0x00E0, 0x00E2, 0x00E3, 0x0000, 0x002C, 0x0000, 0x0000, 0x002C, 0x002C, 0x0000, 0x5221, 0x0050, 0x0050, 0x0051, 0x004F }
        },
        /* Layer 1: Fn layer (F1..F12, BLE/2.4G, Soft-Lock, mode, bootloader, BLE-only battery/pair) */
        {
            { 0x0035, 0x003A, 0x003B, 0x003C, 0x003D, 0x003E, 0x003F, 0x0040, 0x0041, 0x0042, 0x0043, 0x0044, 0x0045, 0x0048, 0x0046 },
            { N, N, N, N, KC_USER_MODE_TOG, N, N, KC_USER_RF_24G, KC_USER_BT_CH1, KC_USER_BT_CH2, KC_USER_BT_CH3, N, N, N, N },
            { KC_USER_SOFT_LOCK, N, N, N, N, N, N, N, N, N, N, N, T, 0x7C00, N },
            { KC_USER_BATT_Q, T, N, N, N, N, N, N, N, KC_USER_BT_UNPAIR, KC_USER_BT_PAIR, N, N, N, N },
            { N, N, N, N, N, N, N, N, N, N, N, N, N, N, N }
        },
        /* Layers 2..4: empty (user-defined in Vial) */
        { { 0 } },
        { { 0 } },
        { { 0 } }
    },
    .reserved2 = 0U,
    .crc32 = 0U
};

#undef N
#undef T

/* ---- Custom (USER) keycode dispatch: single source of truth ---- */

typedef enum {
    UK_BLE_CMD = 0,  /* value = BLE_CMD_* sent to nRF51822 on press */
    UK_MODE_TOG,     /* USB / wireless toggle */
    UK_SOFT_LOCK,    /* Soft-Lock request */
    UK_BLE_EXTRA,    /* value = KEYMAP_BLE_EXTRA_* bit, BLE report only */
    UK_CONSUMER,     /* value = HID consumer usage (page 0x0C) while held */
    UK_SYSTEM,       /* value = HID System Control usage (Generic Desktop page 0x01) while held */
    UK_COMBO,        /* mods + value (HID key) while held */
    UK_HOST_TOG      /* Vial / VIA host-mode toggle */
} user_key_type_t;

typedef struct {
    uint16_t kc;
    uint8_t  type;
    uint8_t  mods;   /* UK_COMBO only: HID modifier bits */
    uint16_t value;
} user_key_t;

static const user_key_t s_user_keys[KC_USER_COUNT] = {
    { KC_USER_BT_CH1,    UK_BLE_CMD,   0U,    BLE_CMD_CH1 },
    { KC_USER_BT_CH2,    UK_BLE_CMD,   0U,    BLE_CMD_CH2 },
    { KC_USER_BT_CH3,    UK_BLE_CMD,   0U,    BLE_CMD_CH3 },
    { KC_USER_RF_24G,    UK_BLE_CMD,   0U,    BLE_CMD_24G },
    { KC_USER_MODE_TOG,  UK_MODE_TOG,  0U,    0U },
    { KC_USER_SOFT_LOCK, UK_SOFT_LOCK, 0U,    0U },
    { KC_USER_BT_UNPAIR, UK_BLE_CMD,   0U,    BLE_CMD_UNPAIR },
    { KC_USER_BT_PAIR,   UK_BLE_EXTRA, 0U,    KEYMAP_BLE_EXTRA_PAIR },
    { KC_USER_BATT_Q,    UK_BLE_EXTRA, 0U,    KEYMAP_BLE_EXTRA_BATT },
    { KC_USER_MAC_MCTL,  UK_CONSUMER,  0U,    0x029FU }, /* AC Desktop Show All Windows */
    { KC_USER_MAC_LPAD,  UK_CONSUMER,  0U,    0x02A0U }, /* QMK KC_LAUNCHPAD; HUT alt 0x02A2 */
    { KC_USER_MAC_SPOT,  UK_CONSUMER,  0U,    0x0221U }, /* AC Search */
    { KC_USER_MAC_DICT,  UK_CONSUMER,  0U,    0x00CFU }, /* Voice Command */
    { KC_USER_MAC_DND,   UK_SYSTEM,    0U,    0x009BU }, /* Generic Desktop 0x9B System Do Not Disturb (as lotlab-nrf52-keyboard);
                                                        * consumer-page 0x9B is NOT Do Not Disturb */
    { KC_USER_MAC_LOCK,  UK_COMBO,     0x09U, 0x0014U }, /* LCtrl + LGUI + Q */
    { KC_USER_MAC_SHOT,  UK_COMBO,     0x0AU, 0x0022U }, /* LShift + LGUI + 5 */
    { KC_USER_HOST_TOG,  UK_HOST_TOG,  0U,    0U },
};

static const user_key_t *find_user_key(uint16_t kc) {
    if (kc < QK_USER_MIN || kc >= (uint16_t)(QK_USER_MIN + KC_USER_COUNT)) return NULL;
    const user_key_t *u = &s_user_keys[kc - QK_USER_MIN];
    return (u->kc == kc) ? u : NULL;
}

/* ---- Keycode classification ---- */

static uint16_t base_keycode_layer0(uint16_t kc) {
    if ((kc >= QK_LAYER_TAP_MIN && kc <= QK_LAYER_TAP_MAX) ||
        (kc >= QK_MOD_TAP_MIN && kc <= QK_MOD_TAP_MAX)) {
        return (uint16_t)(kc & 0x00FFU);
    }
    return kc;
}

static bool is_raw_hid_key(uint16_t code) {
    return code >= KC_RAW_MIN && code <= KC_RAW_MAX;
}

bool keymap_is_internal_kc(uint16_t kc) {
    return kc == QK_BOOT || kc == QK_CLEAR_EEPROM ||
           (kc >= QK_USER_MIN && kc <= QK_USER_MAX) ||
           (kc >= QK_TO_MIN && kc <= QK_TO_MAX) ||
           (kc >= QK_TG_MIN && kc <= QK_TG_MAX) ||
           (kc >= QK_MO_MIN && kc <= QK_MO_MAX) ||
           (kc >= QK_DEF_LAYER_MIN && kc <= QK_DEF_LAYER_MAX);
}

typedef struct {
    uint16_t kc;
    uint16_t usage;
} consumer_map_t;

/* Vial v5 consumer-range basic keycodes -> HID consumer usages (QMK report.h; Apple Eject 0xB8) */
static const consumer_map_t s_consumer_map[] = {
    { KC_AUDIO_MUTE,     0x00E2U },
    { KC_AUDIO_VOL_UP,   0x00E9U },
    { KC_AUDIO_VOL_DOWN, 0x00EAU },
    { KC_MEDIA_NEXT,     0x00B5U },
    { KC_MEDIA_PREV,     0x00B6U },
    { KC_MEDIA_STOP,     0x00B7U },
    { KC_MEDIA_PLAY,     0x00CDU },
    { KC_MEDIA_SELECT,   0x0183U },
    { KC_EJECT,          0x00B8U },
    { KC_MAIL,           0x018AU },
    { KC_CALCULATOR,     0x0192U },
    { KC_MY_COMPUTER,    0x0194U },
    { KC_WWW_SEARCH,     0x0221U },
    { KC_WWW_HOME,       0x0223U },
    { KC_WWW_BACK,       0x0224U },
    { KC_WWW_FORWARD,    0x0225U },
    { KC_WWW_STOP,       0x0226U },
    { KC_WWW_REFRESH,    0x0227U },
    { KC_WWW_FAVORITES,  0x022AU },
    { KC_FAST_FORWARD,   0x00B3U },
    { KC_REWIND,         0x00B4U },
    { KC_BRIGHTNESS_UP,  0x006FU },
    { KC_BRIGHTNESS_DN,  0x0070U },
    { KC_MISSION_CTRL,   0x029FU },
    { KC_LAUNCHPAD,      0x02A0U },
};

uint16_t keymap_consumer_usage(uint16_t kc) {
    const user_key_t *u = find_user_key(kc);
    if (u != NULL) {
        return (u->type == UK_CONSUMER) ? u->value : 0U;
    }
    for (size_t i = 0; i < sizeof(s_consumer_map) / sizeof(s_consumer_map[0]); i++) {
        if (s_consumer_map[i].kc == kc) return s_consumer_map[i].usage;
    }
    return 0U;
}

static uint16_t qmk_system_to_hid(uint16_t kc) {
    switch (kc) {
        case KC_SYSTEM_POWER: return 0x0081U;
        case KC_SYSTEM_SLEEP: return 0x0082U;
        case KC_SYSTEM_WAKE:  return 0x0083U;
        default:              return 0U;
    }
}

static uint8_t qmk_mods_to_hid(uint8_t qmk_mods5) {
    /* QMK 5-bit mods: bit4=right_hand, bits0..3 = LCTL, LSFT, LALT, LGUI */
    uint8_t low4 = (uint8_t)(qmk_mods5 & 0x0FU);
    return (qmk_mods5 & 0x10U) ? (uint8_t)(low4 << 4) : low4;
}

/* ---- State ---- */

void keymap_state_init(keymap_state_t *st) {
    memset(st, 0, sizeof(*st));
}

void keymap_state_reset_keys(keymap_state_t *st) {
    uint8_t layer = st->default_layer;
    memset(st, 0, sizeof(*st));
    st->default_layer = layer;
}

void keymap_state_set_default_layer(keymap_state_t *st, uint8_t layer) {
    if (layer < KEYMAP_LAYERS) {
        st->default_layer = layer;
        st->toggle_mask = 0U;
    }
}

bool keymap_has_pending_tap(const keymap_state_t *st) {
    for (uint8_t i = 0; i < PENDING_TAP_SLOTS; i++) {
        if (st->pending_tap_kc[i] != 0U) return true;
    }
    return false;
}

static void push_pending_tap(keymap_state_t *st, uint8_t kc, uint32_t until_ms) {
    for (uint8_t i = 0; i < PENDING_TAP_SLOTS; i++) {
        if (st->pending_tap_kc[i] == 0U) {
            st->pending_tap_kc[i] = kc;
            st->pending_tap_until_ms[i] = until_ms;
            return;
        }
    }
    /* Queue full: replace the entry that expires first */
    uint8_t oldest = 0U;
    for (uint8_t i = 1; i < PENDING_TAP_SLOTS; i++) {
        if ((int32_t)(st->pending_tap_until_ms[i] - st->pending_tap_until_ms[oldest]) < 0) oldest = i;
    }
    st->pending_tap_kc[oldest] = kc;
    st->pending_tap_until_ms[oldest] = until_ms;
}

uint16_t keymap_resolve_key(const dk6064_nv_config_t *cfg, uint8_t layer_mask, uint8_t row, uint8_t col) {
    if (row >= MATRIX_ROWS || col >= MATRIX_COLS) return KC_NO;
    for (int8_t l = (int8_t)KEYMAP_LAYERS - 1; l >= 0; l--) {
        if ((layer_mask & (uint8_t)(1U << (uint8_t)l)) != 0U) {
            uint16_t kc = cfg->keymap[l][row][col];
            if (kc != KC_TRANSPARENT) {
                return kc;
            }
        }
    }
    return cfg->keymap[0][row][col];
}

static uint8_t compute_active_layer_mask(const keymap_state_t *st, uint32_t now_ms) {
    uint8_t mask = (uint8_t)(1U << st->default_layer) | st->toggle_mask | 0x01U;
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if (!st->is_held[r][c]) continue;
            uint16_t kc = st->latched_kc[r][c];
            if (kc >= QK_MO_MIN && kc <= QK_MO_MAX) {
                uint8_t layer = (uint8_t)(kc & 0x1FU);
                if (layer < KEYMAP_LAYERS) {
                    mask |= (uint8_t)(1U << layer);
                }
            } else if (kc >= QK_LAYER_TAP_MIN && kc <= QK_LAYER_TAP_MAX) {
                if ((uint32_t)(now_ms - st->press_time_ms[r][c]) >= TAPPING_TERM_MS) {
                    uint8_t layer = (uint8_t)((kc >> 8) & 0x0FU);
                    if (layer < KEYMAP_LAYERS) {
                        mask |= (uint8_t)(1U << layer);
                    }
                }
            }
        }
    }
    return mask;
}

static void add_hid_key(uint8_t keys[6], uint8_t *nkeys, uint8_t code) {
    if (!is_raw_hid_key(code)) return;
    for (uint8_t i = 0; i < *nkeys; i++) {
        if (keys[i] == code) return;
    }
    if (*nkeys < 6U) {
        keys[(*nkeys)++] = code;
    }
}

/* ---- Main processing ---- */

void keymap_process_matrix(const dk6064_nv_config_t *cfg,
                           const uint16_t matrix_state[MATRIX_ROWS],
                           uint32_t now_ms,
                           keymap_state_t *st,
                           keymap_output_t *out) {
    memset(out, 0, sizeof(*out));
    uint8_t nkeys = 0U;

    /* Pass 1: releases first so layer state updates cleanly */
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        uint16_t released = (uint16_t)(st->prev_matrix[r] & (uint16_t)~matrix_state[r]);
        if (released == 0U) continue;
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if ((released & (uint16_t)(1U << c)) == 0U) continue;
            uint16_t kc = st->latched_kc[r][c];
            uint32_t held_ms = (uint32_t)(now_ms - st->press_time_ms[r][c]);
            st->is_held[r][c] = false;
            st->latched_kc[r][c] = KC_NO;

            /* Tap on LT(layer, kc) / MT(mod, kc) released before tapping term (raw HID keys only) */
            if (held_ms < TAPPING_TERM_MS &&
                ((kc >= QK_LAYER_TAP_MIN && kc <= QK_LAYER_TAP_MAX) ||
                 (kc >= QK_MOD_TAP_MIN && kc <= QK_MOD_TAP_MAX))) {
                uint8_t tap_kc = (uint8_t)(kc & 0xFFU);
                if (is_raw_hid_key(tap_kc)) {
                    push_pending_tap(st, tap_kc, now_ms + TAP_HOLD_MS);
                }
            }
        }
    }

    /* Pass 2: new presses use the currently active layers */
    uint8_t layer_mask = compute_active_layer_mask(st, now_ms);
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        uint16_t pressed = (uint16_t)(matrix_state[r] & (uint16_t)~st->prev_matrix[r]);
        if (pressed == 0U) continue;
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if ((pressed & (uint16_t)(1U << c)) == 0U) continue;
            uint16_t kc = keymap_resolve_key(cfg, layer_mask, r, c);
            st->is_held[r][c] = true;
            st->latched_kc[r][c] = kc;
            st->press_time_ms[r][c] = now_ms;

            const user_key_t *u = find_user_key(kc);
            if (u != NULL) {
                if (u->type == UK_BLE_CMD) {
                    out->ble_cmd = (uint8_t)u->value;
                } else if (u->type == UK_MODE_TOG) {
                    out->req_toggle_mode = true;
                } else if (u->type == UK_HOST_TOG) {
                    out->req_toggle_host = true;
                } else if (u->type == UK_SOFT_LOCK) {
                    out->req_soft_lock = true;
                }
            } else if (kc == QK_BOOT) {
                out->req_bootloader = true;
            } else if (kc == QK_CLEAR_EEPROM) {
                out->req_ee_clear = true;
            } else if (kc >= QK_DEF_LAYER_MIN && kc <= QK_DEF_LAYER_MAX) {
                /* DF(x): RAM-only default layer change */
                keymap_state_set_default_layer(st, (uint8_t)(kc & 0x1FU));
                layer_mask = compute_active_layer_mask(st, now_ms);
            } else if (kc >= QK_TO_MIN && kc <= QK_TO_MAX) {
                /* TO(x): activate layer x as the only toggle; never changes default_layer */
                uint8_t l = (uint8_t)(kc & 0x1FU);
                if (l < KEYMAP_LAYERS) {
                    st->toggle_mask = (l == st->default_layer) ? 0U : (uint8_t)(1U << l);
                }
                layer_mask = compute_active_layer_mask(st, now_ms);
            } else if (kc >= QK_TG_MIN && kc <= QK_TG_MAX) {
                uint8_t l = (uint8_t)(kc & 0x1FU);
                if (l < KEYMAP_LAYERS) {
                    st->toggle_mask ^= (uint8_t)(1U << l);
                }
                layer_mask = compute_active_layer_mask(st, now_ms);
            } else if (kc >= QK_MO_MIN && kc <= QK_MO_MAX) {
                layer_mask = compute_active_layer_mask(st, now_ms);
            }
        }
    }

    /* Pass 3: build HID reports from all held keys */
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if (!st->is_held[r][c]) continue;
            uint16_t kc = st->latched_kc[r][c];
            if (kc == KC_NO || kc == KC_TRANSPARENT) continue;

            const user_key_t *u = find_user_key(kc);
            if (u != NULL) {
                if (u->type == UK_CONSUMER) {
                    out->consumer_usage = u->value;
                } else if (u->type == UK_SYSTEM) {
                    out->system_usage = u->value;
                } else if (u->type == UK_COMBO) {
                    out->mods |= u->mods;
                    add_hid_key(out->keys, &nkeys, (uint8_t)u->value);
                } else if (u->type == UK_BLE_EXTRA) {
                    /* BLE-only nRF51822 keys: kept out of `keys` so USB never sees them */
                    out->ble_extra |= (uint8_t)u->value;
                }
                continue;
            }
            if (keymap_is_internal_kc(kc)) continue;
            if (kc >= QK_LAYER_TAP_MIN && kc <= QK_LAYER_TAP_MAX) continue;

            if (kc >= QK_MODS_MIN && kc <= QK_MODS_MAX) {
                /* Modified key, e.g. LCTL(KC_C). Non-HID low byte (consumer range) adds only the mods. */
                out->mods |= qmk_mods_to_hid((uint8_t)((kc >> 8) & 0x1FU));
                add_hid_key(out->keys, &nkeys, (uint8_t)(kc & 0xFFU));
                continue;
            }
            if (kc >= QK_MOD_TAP_MIN && kc <= QK_MOD_TAP_MAX) {
                if ((uint32_t)(now_ms - st->press_time_ms[r][c]) >= TAPPING_TERM_MS) {
                    out->mods |= qmk_mods_to_hid((uint8_t)((kc >> 8) & 0x1FU));
                }
                continue;
            }

            uint16_t cons = keymap_consumer_usage(kc);
            if (cons != 0U) {
                out->consumer_usage = cons;
                continue;
            }
            uint16_t sys = qmk_system_to_hid(kc);
            if (sys != 0U) {
                out->system_usage = sys;
                continue;
            }

            if (kc >= KC_LCTRL && kc <= KC_RGUI) {
                out->mods |= (uint8_t)(1U << (kc - KC_LCTRL));
            } else if (kc <= 0x00FFU) {
                /* Raw keyboard usages 0x04..0xA4 only; unmapped 0xA5..0xDF, mouse keys 0xF0.. and unsupported quantum codes are dropped */
                add_hid_key(out->keys, &nkeys, (uint8_t)kc);
            }
        }
    }

    /* Emit queued tap keys for TAP_HOLD_MS so hosts reliably sample press + release */
    for (uint8_t i = 0; i < PENDING_TAP_SLOTS; i++) {
        if (st->pending_tap_kc[i] == 0U) continue;
        if ((int32_t)(st->pending_tap_until_ms[i] - now_ms) > 0) {
            add_hid_key(out->keys, &nkeys, st->pending_tap_kc[i]);
        } else {
            st->pending_tap_kc[i] = 0U;
        }
    }

    if (out->mods != st->last_mods || memcmp(out->keys, st->last_keys, 6U) != 0 ||
        out->ble_extra != st->last_ble_extra) {
        out->kb_changed = true;
        st->last_mods = out->mods;
        memcpy(st->last_keys, out->keys, 6U);
        st->last_ble_extra = out->ble_extra;
    }
    if (out->consumer_usage != st->last_consumer) {
        out->consumer_changed = true;
        st->last_consumer = out->consumer_usage;
    }
    if (out->system_usage != st->last_system) {
        out->system_changed = true;
        st->last_system = out->system_usage;
    }

    memcpy(st->prev_matrix, matrix_state, sizeof(st->prev_matrix));
}

/* ---- Unlock combo (Soft-Lock: Space + U, no H/J traps, <= 3 keys) ---- */

bool keymap_check_unlock_combo(const dk6064_nv_config_t *cfg,
                               const uint16_t matrix_state[MATRIX_ROWS]) {
    bool has_space = false;
    bool has_u = false;
    bool has_trap = false;
    uint8_t total_pressed = 0U;

    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        uint16_t row_bits = matrix_state[r];
        if (row_bits == 0U) continue;
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if ((row_bits & (uint16_t)(1U << c)) == 0U) continue;
            total_pressed++;
            uint16_t kc = base_keycode_layer0(cfg->keymap[0][r][c]);
            if (kc == 0x002CU) {        /* KC_SPACE */
                has_space = true;
            } else if (kc == 0x0018U) { /* KC_U */
                has_u = true;
            } else if (kc == 0x000BU || kc == 0x000DU) { /* KC_H or KC_J trap keys */
                has_trap = true;
            }
        }
    }

    return has_space && has_u && !has_trap && (total_pressed <= 3U);
}

void keymap_get_unlock_wake_masks(const dk6064_nv_config_t *cfg,
                                  uint8_t *out_row_mask,
                                  uint16_t *out_col_mask) {
    uint8_t rm = 0U;
    uint16_t cm = 0U;

    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if (base_keycode_layer0(cfg->keymap[0][r][c]) == 0x0018U) { /* KC_U */
                rm |= (uint8_t)(1U << r);
                cm |= (uint16_t)(1U << c);
            }
        }
    }

    if (rm == 0U || cm == 0U) {
        /* Fallback to physical DK6064 'U' key position (Row 1, Col 7) */
        rm = (uint8_t)(1U << 1U);
        cm = (uint16_t)(1U << 7U);
    }

    *out_row_mask = rm;
    *out_col_mask = cm;
}

/* ---- NV v2 -> v3 migration ---- */

/* Legacy F-key commands of v1/v2 firmware -> v5 USER00..USER08 literals (pinned for v3->v4). */
static uint16_t migrate_legacy_fkey(uint16_t kc) {
    switch (kc) {
        case 0x0069U: return 0x5F88U; /* F14 -> v5 USER08 BATT_Q */
        case 0x006AU: return 0x5F85U; /* F15 -> v5 USER05 SOFT_LOCK */
        case 0x006BU: return 0x5F84U; /* F16 -> v5 USER04 MODE_TOG */
        case 0x006CU: return 0x5F84U; /* F17 -> v5 USER04 MODE_TOG */
        case 0x006DU: return 0x5F83U; /* F18 -> v5 USER03 RF_24G */
        case 0x006EU: return 0x5F81U; /* F19 -> v5 USER01 BT_CH2 */
        case 0x006FU: return 0x5F82U; /* F20 -> v5 USER02 BT_CH3 */
        case 0x0071U: return 0x5F86U; /* F22 -> v5 USER06 BT_UNPAIR */
        case 0x0072U: return 0x5F80U; /* F23 -> v5 USER00 BT_CH1 */
        case 0x0073U: return 0x5F87U; /* F24 -> v5 USER07 BT_PAIR */
        default:      return kc;
    }
}

void keymap_migrate_nv_v2_to_v3(dk6064_nv_config_t *cfg) {
    for (uint8_t l = 0; l < KEYMAP_LAYERS; l++) {
        for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
            for (uint8_t c = 0; c < MATRIX_COLS; c++) {
                cfg->keymap[l][r][c] = migrate_legacy_fkey(cfg->keymap[l][r][c]);
            }
        }
    }

    /* ISO extra keys: old default 0x0031 (backslash) -> NUHS (2,12) / NUBS (3,1); Layer 1 copies -> TRNS */
    if (cfg->keymap[0][2][12] == 0x0031U) cfg->keymap[0][2][12] = 0x0032U;
    if (cfg->keymap[0][3][1] == 0x0031U) cfg->keymap[0][3][1] = 0x0064U;
    if (cfg->keymap[1][2][12] == 0x0031U) cfg->keymap[1][2][12] = KC_TRANSPARENT;
    if (cfg->keymap[1][3][1] == 0x0031U) cfg->keymap[1][3][1] = KC_TRANSPARENT;

    cfg->host_mode = 0U;
}

static uint8_t migrate_v5_mouse_byte(uint8_t b) {
    if (b >= 0xF0U && b <= 0xF3U) return (uint8_t)(b - 0xF0U + 0xCDU);
    if (b >= 0xF4U && b <= 0xF8U) return (uint8_t)(b - 0xF4U + 0xD1U);
    if (b >= 0xF9U && b <= 0xFCU) return (uint8_t)(b - 0xF9U + 0xD9U);
    if (b >= 0xFDU)               return (uint8_t)(b - 0xFDU + 0xDDU);
    return b;
}

uint16_t keymap_migrate_v5_to_v6_kc(uint16_t kc) {
    if (kc <= 0x00EFU) return kc;
    if (kc <= 0x00FFU) return (uint16_t)migrate_v5_mouse_byte((uint8_t)kc);
    if ((kc >= 0x0100U && kc <= 0x1FFFU) || (kc >= 0x4000U && kc <= 0x4FFFU)) {
        uint8_t lo = migrate_v5_mouse_byte((uint8_t)(kc & 0xFFU));
        return (uint16_t)((kc & 0xFF00U) | lo);
    }
    if (kc >= 0x5010U && kc <= 0x501FU) return (uint16_t)(0x5200U + (kc - 0x5010U));
    if (kc >= 0x5100U && kc <= 0x511FU) return (uint16_t)(0x5220U + (kc - 0x5100U));
    if (kc >= 0x5200U && kc <= 0x521FU) return (uint16_t)(0x5240U + (kc - 0x5200U));
    if (kc >= 0x5300U && kc <= 0x531FU) return (uint16_t)(0x5260U + (kc - 0x5300U));
    if (kc >= 0x5400U && kc <= 0x541FU) return (uint16_t)(0x5280U + (kc - 0x5400U));
    if (kc >= 0x5500U && kc <= 0x551FU) return (uint16_t)(0x52A0U + (kc & 0x1FU));
    if (kc >= 0x5800U && kc <= 0x581FU) return (uint16_t)(0x52C0U + (kc - 0x5800U));
    if (kc == 0x5C00U) return 0x7C00U;
    if (kc == 0x5CDFU) return 0x7C03U;
    if (kc >= 0x5F80U && kc <= 0x5FBFU) return (uint16_t)(0x7E00U + (kc - 0x5F80U));
    if (kc >= 0x6000U && kc <= 0x7FFFU) {
        uint16_t v6 = (uint16_t)(kc - 0x4000U);
        uint8_t lo = migrate_v5_mouse_byte((uint8_t)(v6 & 0xFFU));
        return (uint16_t)((v6 & 0xFF00U) | lo);
    }
    return 0x0000U;
}

void keymap_migrate_nv_v3_to_v4(dk6064_nv_config_t *cfg) {
    for (uint8_t l = 0; l < KEYMAP_LAYERS; l++) {
        for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
            for (uint8_t c = 0; c < MATRIX_COLS; c++) {
                cfg->keymap[l][r][c] = keymap_migrate_v5_to_v6_kc(cfg->keymap[l][r][c]);
            }
        }
    }
}
