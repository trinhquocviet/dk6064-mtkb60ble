#include "keyboard/keymap.h"
#include "protocol/ble_bridge.h"
#include <string.h>

#define N KC_NO
#define T KC_TRANSPARENT

const mtkb60ble_nv_config_t g_mtkb60ble_defaults = {
    .magic = MTKB60BLE_NV_MAGIC,
    .version = MTKB60BLE_NV_VERSION,
    .layout_options = 0x0008U, /* Live stock EEPROM layout option: ANSI / 6.25u SpaceROW */
    .light_stop_ms = 50U,
    .deep_sleep_sec = 300U,
    .ble_wake_ms = 20U,
    .led_flags = LED_FLAGS_DEFAULT,
    .host_mode = 0U,
    .keymap = {
        /* Layer 0: identical to the live MTKB60BLE EEPROM dump (Vial v6 codes: LT(1,CAPS)=0x4139, MO(1)=0x5221).
         * Open item: verify physical 2u Backspace col (0,13)=BSPC vs (0,14)=GRV.
         */
        {
            { 0x0029, 0x001E, 0x001F, 0x0020, 0x0021, 0x0022, 0x0023, 0x0024, 0x0025, 0x0026, 0x0027, 0x002D, 0x002E, 0x002A, 0x0035 },
            { 0x002B, 0x0014, 0x001A, 0x0008, 0x0015, 0x0017, 0x001C, 0x0018, 0x000C, 0x0012, 0x0013, 0x002F, 0x0030, 0x0031, N },
            { 0x4139, 0x0004, 0x0016, 0x0007, 0x0009, 0x000A, 0x000B, 0x000D, 0x000E, 0x000F, 0x0033, 0x0034, 0x0032, 0x0028, N },
            { 0x00E1, 0x0064, 0x001D, 0x001B, 0x0006, 0x0019, 0x0005, 0x0011, 0x0010, 0x0036, 0x0037, 0x0038, 0x00E5, 0x0052, 0x004C },
            { 0x00E0, 0x00E3, 0x00E2, 0x002C, N, N, N, 0x002C, 0x002C, KC_MO(1), 0x0050, 0x0050, 0x0051, N, 0x004F }
        },
        /* Layer 1: identical to the live EEPROM dump except (3,0) stock RADIO_DFU -> KC_TRANSPARENT and (1,4) Fn+R = MODE_TOG */
        {
            { 0x0035, 0x003A, 0x003B, 0x003C, 0x003D, 0x003E, 0x003F, 0x0040, 0x0041, 0x0042, 0x0043, 0x0044, 0x0045, 0x0035, 0x004C },
            { KC_USER_BT_UNPAIR, T, 0x0052, T, KC_USER_MODE_TOG, T, T, KC_USER_RF_24G, KC_USER_BT_CH1, KC_USER_BT_CH2, KC_USER_BT_CH3, T, T, T, N },
            { KC_USER_SOFT_LOCK, 0x0050, 0x0051, 0x004F, T, T, T, T, T, T, T, T, 0x0032, T, N },
            { T, 0x0064, KC_USER_BATT_Q, T, T, T, T, T, T, T, T, QK_BOOT, 0x00E5, T, T },
            { T, T, T, 0x002C, N, N, N, T, 0x002C, KC_MO(1), T, 0x0050, T, N, T }
        },
        { { 0 } },
        { { 0 } },
        { { 0 } }
    },
    .reserved2 = 0U,
    .crc32 = 0U
};

#undef N
#undef T

typedef enum {
    UK_BLE_CMD = 0,
    UK_MODE_TOG,
    UK_HOST_TOG,
    UK_SOFT_LOCK,
    UK_BATT_Q,
    UK_NOOP,
    UK_CONSUMER,
    UK_SYSTEM,
    UK_COMBO
} user_key_type_t;

typedef struct {
    uint16_t kc;
    uint8_t  type;
    uint8_t  mods;
    uint16_t value;
} user_key_t;

static const user_key_t s_user_keys[KC_USER_COUNT] = {
    { KC_USER_BT_CH1,    UK_BLE_CMD,   0U,    BLE_CMD_CH1 },
    { KC_USER_BT_CH2,    UK_BLE_CMD,   0U,    BLE_CMD_CH2 },
    { KC_USER_BT_CH3,    UK_BLE_CMD,   0U,    BLE_CMD_CH3 },
    { KC_USER_RF_24G,    UK_BLE_CMD,   0U,    BLE_CMD_24G },
    { KC_USER_BT_UNPAIR, UK_BLE_CMD,   0U,    BLE_CMD_UNPAIR },
    { KC_USER_RSVD_05,   UK_NOOP,      0U,    0U }, /* stock RADIO_DFU: never forwarded to nRF51822 */
    { KC_USER_SOFT_LOCK, UK_SOFT_LOCK, 0U,    0U },
    { KC_USER_BATT_Q,    UK_BATT_Q,    0U,    0U },
    { KC_USER_MODE_TOG,  UK_MODE_TOG,  0U,    0U },
    { KC_USER_BT_PAIR,   UK_NOOP,      0U,    0U }, /* [UNVERIFIED] omitted from default keymap */
    { KC_USER_MAC_MCTL,  UK_CONSUMER,  0U,    0x029FU },
    { KC_USER_MAC_LPAD,  UK_CONSUMER,  0U,    0x02A0U },
    { KC_USER_MAC_SPOT,  UK_CONSUMER,  0U,    0x0221U },
    { KC_USER_MAC_DICT,  UK_CONSUMER,  0U,    0x00CFU },
    { KC_USER_MAC_DND,   UK_SYSTEM,    0U,    0x009BU },
    { KC_USER_MAC_LOCK,  UK_COMBO,     0x09U, 0x0014U },
    { KC_USER_MAC_SHOT,  UK_COMBO,     0x0AU, 0x0022U },
    { KC_USER_HOST_TOG,  UK_HOST_TOG,  0U,    0U },
};

static const user_key_t *find_user_key(uint16_t kc) {
    if (kc < QK_USER_MIN || kc >= (uint16_t)(QK_USER_MIN + KC_USER_COUNT)) return NULL;
    const user_key_t *u = &s_user_keys[kc - QK_USER_MIN];
    return (u->kc == kc) ? u : NULL;
}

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
    uint8_t low4 = (uint8_t)(qmk_mods5 & 0x0FU);
    return (qmk_mods5 & 0x10U) ? (uint8_t)(low4 << 4) : low4;
}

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
    uint8_t oldest = 0U;
    for (uint8_t i = 1; i < PENDING_TAP_SLOTS; i++) {
        if ((int32_t)(st->pending_tap_until_ms[i] - st->pending_tap_until_ms[oldest]) < 0) oldest = i;
    }
    st->pending_tap_kc[oldest] = kc;
    st->pending_tap_until_ms[oldest] = until_ms;
}

uint16_t keymap_resolve_key(const mtkb60ble_nv_config_t *cfg, uint8_t layer_mask, uint8_t row, uint8_t col) {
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

void keymap_process_matrix(const mtkb60ble_nv_config_t *cfg,
                           const uint16_t matrix_state[MATRIX_ROWS],
                           uint32_t now_ms,
                           keymap_state_t *st,
                           keymap_output_t *out) {
    memset(out, 0, sizeof(*out));
    uint8_t nkeys = 0U;

    /* Pass 1: releases first */
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        uint16_t released = (uint16_t)(st->prev_matrix[r] & (uint16_t)~matrix_state[r]);
        if (released == 0U) continue;
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if ((released & (uint16_t)(1U << c)) == 0U) continue;
            uint16_t kc = st->latched_kc[r][c];
            uint32_t held_ms = (uint32_t)(now_ms - st->press_time_ms[r][c]);
            st->is_held[r][c] = false;
            st->latched_kc[r][c] = KC_NO;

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

    /* Pass 2: new presses */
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
                } else if (u->type == UK_BATT_Q) {
                    out->req_batt_query = true;
                }
            } else if (kc == QK_BOOT) {
                out->req_bootloader = true;
            } else if (kc == QK_CLEAR_EEPROM) {
                out->req_ee_clear = true;
            } else if (kc >= QK_DEF_LAYER_MIN && kc <= QK_DEF_LAYER_MAX) {
                keymap_state_set_default_layer(st, (uint8_t)(kc & 0x1FU));
                layer_mask = compute_active_layer_mask(st, now_ms);
            } else if (kc >= QK_TO_MIN && kc <= QK_TO_MAX) {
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

    /* Pass 3: held keys -> USB/BLE HID reports */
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
                }
                continue;
            }
            if (keymap_is_internal_kc(kc)) continue;
            if (kc >= QK_LAYER_TAP_MIN && kc <= QK_LAYER_TAP_MAX) continue;

            if (kc >= QK_MODS_MIN && kc <= QK_MODS_MAX) {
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
                /* Raw keyboard usages 0x04..0xA4 only; unsupported quantum codes (> 0x00FF) are dropped */
                add_hid_key(out->keys, &nkeys, (uint8_t)kc);
            }
        }
    }

    for (uint8_t i = 0; i < PENDING_TAP_SLOTS; i++) {
        if (st->pending_tap_kc[i] == 0U) continue;
        if ((int32_t)(st->pending_tap_until_ms[i] - now_ms) > 0) {
            add_hid_key(out->keys, &nkeys, st->pending_tap_kc[i]);
        } else {
            st->pending_tap_kc[i] = 0U;
        }
    }

    if (out->mods != st->last_mods || memcmp(out->keys, st->last_keys, 6U) != 0) {
        out->kb_changed = true;
        st->last_mods = out->mods;
        memcpy(st->last_keys, out->keys, 6U);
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

bool keymap_check_unlock_combo(const mtkb60ble_nv_config_t *cfg,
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
            if (kc == 0x002CU) {
                has_space = true;
            } else if (kc == 0x0018U) {
                has_u = true;
            } else if (kc == 0x000BU || kc == 0x000DU) {
                has_trap = true;
            }
        }
    }

    return has_space && has_u && !has_trap && (total_pressed <= 3U);
}

void keymap_get_unlock_wake_masks(const mtkb60ble_nv_config_t *cfg,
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
        rm = (uint8_t)(1U << 1U);
        cm = (uint16_t)(1U << 7U);
    }

    *out_row_mask = rm;
    *out_col_mask = cm;
}
