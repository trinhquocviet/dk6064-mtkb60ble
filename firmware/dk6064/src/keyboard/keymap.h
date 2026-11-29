#ifndef KEYBOARD_KEYMAP_H
#define KEYBOARD_KEYMAP_H

#include <stdbool.h>
#include <stdint.h>
#include "board_dk6064.h"
#include "hal/flash_store.h"

/* QMK/Vial basic keycodes */
#define KC_NO             0x0000U
#define KC_TRANSPARENT    0x0001U
#define KC_A              0x0004U
#define KC_LCTRL          0x00E0U
#define KC_RGUI           0x00E7U

/* Consumer keycodes (QMK basic range) */
#define KC_AUDIO_MUTE     0x00A8U
#define KC_AUDIO_VOL_UP   0x00A9U
#define KC_AUDIO_VOL_DOWN 0x00AAU
#define KC_MEDIA_NEXT     0x00ABU
#define KC_MEDIA_PREV     0x00ACU
#define KC_MEDIA_STOP     0x00ADU
#define KC_MEDIA_PLAY     0x00AEU
#define KC_MEDIA_SELECT   0x00AFU
#define KC_EJECT          0x00B0U /* Apple HID 0x00B8 */
#define KC_MAIL           0x00B1U
#define KC_CALCULATOR     0x00B2U
#define KC_MY_COMPUTER    0x00B3U
#define KC_WWW_SEARCH     0x00B4U /* macOS Spotlight: HID AC Search 0x0221 */
#define KC_WWW_HOME       0x00B5U
#define KC_WWW_BACK       0x00B6U
#define KC_WWW_FORWARD    0x00B7U
#define KC_WWW_STOP       0x00B8U
#define KC_WWW_REFRESH    0x00B9U
#define KC_WWW_FAVORITES  0x00BAU
#define KC_FAST_FORWARD   0x00BBU /* HID 0x00B3 */
#define KC_REWIND         0x00BCU /* HID 0x00B4 */
#define KC_BRIGHTNESS_UP  0x00BDU
#define KC_BRIGHTNESS_DN  0x00BEU
#define KC_MISSION_CTRL   0x00C1U /* macOS Mission Control (VIA Media): consumer 0x029F */
#define KC_LAUNCHPAD      0x00C2U /* macOS Launchpad (VIA Media): consumer 0x02A0 */

/* QMK System keycodes */
#define KC_SYSTEM_POWER   0x00A5U
#define KC_SYSTEM_SLEEP   0x00A6U
#define KC_SYSTEM_WAKE    0x00A7U

/* Vial v6 quantum keycode ranges (values verified against vial-gui keycodes_v6.py) */
#define QK_MODS_MIN       0x0100U
#define QK_MODS_MAX       0x1FFFU
#define QK_MOD_TAP_MIN    0x2000U
#define QK_MOD_TAP_MAX    0x3FFFU
#define QK_LAYER_TAP_MIN  0x4000U
#define QK_LAYER_TAP_MAX  0x4FFFU
#define QK_TO_MIN         0x5200U /* TO(x) = 0x5200 + x, x = 0..31 */
#define QK_TO_MAX         0x521FU
#define QK_MO_MIN         0x5220U
#define QK_MO_MAX         0x523FU
#define QK_DEF_LAYER_MIN  0x5240U /* DF(x) = 0x5240 + x */
#define QK_DEF_LAYER_MAX  0x525FU
#define QK_TG_MIN         0x5260U
#define QK_TG_MAX         0x527FU
#define QK_BOOT           0x7C00U
#define QK_CLEAR_EEPROM   0x7C03U

/* Vial custom keycodes: USER00 = QK_KB = 0x7E00 (64 slots in Vial v6).
 * Order is the binary contract with vial/dk6064.vial.json `customKeycodes` (append-only!).
 * Macro suffix == JSON `name` (checked by tests/test_vial_json.py). */
#define QK_USER_MIN      0x7E00U
#define QK_USER_MAX      0x7E3FU
#define KC_USER(n)       ((uint16_t)(QK_USER_MIN + (n)))
#define KC_USER_BT_CH1    KC_USER(0)
#define KC_USER_BT_CH2    KC_USER(1)
#define KC_USER_BT_CH3    KC_USER(2)
#define KC_USER_RF_24G    KC_USER(3)
#define KC_USER_MODE_TOG  KC_USER(4)
#define KC_USER_SOFT_LOCK KC_USER(5)
#define KC_USER_BT_UNPAIR KC_USER(6)
#define KC_USER_BT_PAIR   KC_USER(7)  /* 0x73 in BLE report only */
#define KC_USER_BATT_Q    KC_USER(8)  /* 0x69 in BLE report only */
#define KC_USER_MAC_MCTL  KC_USER(9)  /* macOS Mission Control, consumer 0x029F */
#define KC_USER_MAC_LPAD  KC_USER(10) /* macOS Launchpad, consumer 0x02A0 */
#define KC_USER_MAC_SPOT  KC_USER(11) /* macOS Spotlight, consumer 0x0221 (AC Search) */
#define KC_USER_MAC_DICT  KC_USER(12) /* macOS Dictation, consumer 0x00CF */
#define KC_USER_MAC_DND   KC_USER(13) /* macOS Do Not Disturb, System Control 0x009B (Generic Desktop page) */
#define KC_USER_MAC_LOCK  KC_USER(14) /* macOS Lock Screen, Ctrl+Cmd+Q */
#define KC_USER_MAC_SHOT  KC_USER(15) /* macOS Screenshot toolbar, Shift+Cmd+5 */
#define KC_USER_HOST_TOG  KC_USER(16) /* Toggle host mode (Vial / VIA) */
#define KC_USER_COUNT     17U

/* Raw HID keyboard usages the firmware may send (QMK 0xA5..0xDF are consumer/system/reserved) */
#define KC_RAW_MIN        0x0004U
#define KC_RAW_MAX        0x00A4U

#define KEYMAP_BLE_EXTRA_BATT 0x01U /* 0x69 battery query */
#define KEYMAP_BLE_EXTRA_PAIR 0x02U /* 0x73 re-pair */

#define TAPPING_TERM_MS   200U
#define TAP_HOLD_MS       15U
#define PENDING_TAP_SLOTS 4U

typedef struct {
    uint8_t  mods;
    uint8_t  keys[6];
    uint16_t consumer_usage;
    uint16_t system_usage;
    bool     kb_changed;
    bool     consumer_changed;
    bool     system_changed;
    bool     req_bootloader;
    bool     req_ee_clear;
    bool     req_toggle_mode;
    bool     req_toggle_host;
    bool     req_soft_lock;
    uint8_t  ble_extra; /* KEYMAP_BLE_EXTRA_* bits: BLE-only nRF51822 keys, added to BLE reports by main.c */
    uint8_t  ble_cmd; /* 0 if none, else BLE_CMD_* */
} keymap_output_t;

typedef struct {
    uint16_t prev_matrix[MATRIX_ROWS];
    uint16_t latched_kc[MATRIX_ROWS][MATRIX_COLS];
    uint32_t press_time_ms[MATRIX_ROWS][MATRIX_COLS];
    bool     is_held[MATRIX_ROWS][MATRIX_COLS];
    uint8_t  default_layer;
    uint8_t  toggle_mask;
    uint8_t  last_mods;
    uint8_t  last_keys[6];
    uint16_t last_consumer;
    uint16_t last_system;
    uint8_t  last_ble_extra;
    uint8_t  pending_tap_kc[PENDING_TAP_SLOTS];
    uint32_t pending_tap_until_ms[PENDING_TAP_SLOTS];
} keymap_state_t;

extern const dk6064_nv_config_t g_dk6064_defaults;

/* Full reset (boot): clears everything, default layer 0. */
void keymap_state_init(keymap_state_t *st);
/* Clears held keys, latches, taps and TO/TG toggles; keeps default_layer (set by DF(x)). */
void keymap_state_reset_keys(keymap_state_t *st);
/* Sets default layer (DF(x)); clears toggles. RAM only. */
void keymap_state_set_default_layer(keymap_state_t *st, uint8_t layer);
bool keymap_has_pending_tap(const keymap_state_t *st);

bool     keymap_is_internal_kc(uint16_t kc);
uint16_t keymap_consumer_usage(uint16_t kc); /* 0 if not a consumer key */
uint16_t keymap_resolve_key(const dk6064_nv_config_t *cfg, uint8_t layer_mask, uint8_t row, uint8_t col);
void keymap_process_matrix(const dk6064_nv_config_t *cfg,
                           const uint16_t matrix_state[MATRIX_ROWS],
                           uint32_t now_ms,
                           keymap_state_t *st,
                           keymap_output_t *out);
bool keymap_check_unlock_combo(const dk6064_nv_config_t *cfg,
                               const uint16_t matrix_state[MATRIX_ROWS]);
void keymap_get_unlock_wake_masks(const dk6064_nv_config_t *cfg,
                                  uint8_t *out_row_mask,
                                  uint16_t *out_col_mask);
/* NV v2 -> v3: legacy F14..F24 -> v5 USER00..USER08 in all layers, ISO keys fix. */
void keymap_migrate_nv_v2_to_v3(dk6064_nv_config_t *cfg);
/* NV v3 -> v4: Vial 5 -> Vial 6 keycode numbering. */
uint16_t keymap_migrate_v5_to_v6_kc(uint16_t kc);
void keymap_migrate_nv_v3_to_v4(dk6064_nv_config_t *cfg);

#endif /* KEYBOARD_KEYMAP_H */
