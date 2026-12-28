#ifndef KEYBOARD_KEYMAP_H
#define KEYBOARD_KEYMAP_H

#include <stdbool.h>
#include <stdint.h>
#include "board.h"
#include "hal/flash_store.h"

#define KC_NO             0x0000U
#define KC_TRANSPARENT    0x0001U
#define KC_A              0x0004U
#define KC_ENTER          0x0028U
#define KC_ESC            0x0029U
#define KC_BSPC           0x002AU
#define KC_TAB            0x002BU
#define KC_SPACE          0x002CU
#define KC_GRAVE          0x0035U
#define KC_CAPS           0x0039U
#define KC_LCTRL          0x00E0U
#define KC_LSHIFT         0x00E1U
#define KC_LALT           0x00E2U
#define KC_LGUI           0x00E3U
#define KC_RCTRL          0x00E4U
#define KC_RSHIFT         0x00E5U
#define KC_RALT           0x00E6U
#define KC_RGUI           0x00E7U

#define QK_MODS_MIN       0x0100U
#define QK_MODS_MAX       0x1FFFU
#define QK_MOD_TAP_MIN    0x2000U
#define QK_MOD_TAP_MAX    0x3FFFU
#define QK_LAYER_TAP_MIN  0x4000U
#define QK_LAYER_TAP_MAX  0x4FFFU
#define QK_TO_BASE        0x5200U
#define QK_MO_BASE        0x5220U
#define QK_DF_BASE        0x5240U
#define QK_TG_BASE        0x5260U
#define QK_TAP_DANCE_MIN  0x5700U
#define QK_TAP_DANCE_MAX  0x5707U
#define QK_MACRO_MIN      0x7700U
#define QK_MACRO_MAX      0x7707U
#define QK_BOOT           0x7C00U
#define QK_CLEAR_EEPROM   0x7C03U
#define QK_GRAVE_ESC      0x7C16U
#define QK_REPEAT         0x7C79U
#define QK_ALT_REPEAT     0x7C7AU

#define KC_USER_BT_CH1    0x7E00U
#define KC_USER_BT_CH2    0x7E01U
#define KC_USER_BT_CH3    0x7E02U
#define KC_USER_RF_24G    0x7E03U
#define KC_USER_BT_UNPAIR 0x7E04U
#define KC_USER_RSVD_05   0x7E05U
#define KC_USER_SOFT_LOCK 0x7E06U
#define KC_USER_BATT_Q    0x7E07U
#define KC_USER_MODE_TOG  0x7E08U
#define KC_USER_BT_PAIR   0x7E09U
#define KC_USER_MAC_MCTL  0x7E0AU
#define KC_USER_MAC_LPAD  0x7E0BU
#define KC_USER_MAC_SPOT  0x7E0CU
#define KC_USER_MAC_DICT  0x7E0DU
#define KC_USER_MAC_DND   0x7E0EU
#define KC_USER_MAC_LOCK  0x7E0FU
#define KC_USER_MAC_SHOT  0x7E10U
#define KC_USER_HOST_TOG  0x7E11U
#define KC_USER_NKRO_TOG  0x7E12U

#define QK_MT(mod5, kc)   ((uint16_t)(0x2000U | (((uint16_t)(mod5) & 0x1FU) << 8U) | ((uint16_t)(kc) & 0xFFU)))
#define QK_LT(layer, kc)  ((uint16_t)(0x4000U | (((uint16_t)(layer) & 0x0FU) << 8U) | ((uint16_t)(kc) & 0xFFU)))
#define QK_MO(layer)      ((uint16_t)(QK_MO_BASE | ((uint16_t)(layer) & 0x1FU)))
#define QK_TG(layer)      ((uint16_t)(QK_TG_BASE | ((uint16_t)(layer) & 0x1FU)))
#define QK_TO(layer)      ((uint16_t)(QK_TO_BASE | ((uint16_t)(layer) & 0x1FU)))
#define QK_DF(layer)      ((uint16_t)(QK_DF_BASE | ((uint16_t)(layer) & 0x1FU)))

#define KEYMAP_MAX_PENDING_TAPS 4U
#define KEYMAP_TAP_HOLD_MS      15UL
#define KEYMAP_NKRO_BYTES       21U
#define KEYMAP_TH_BUF_MAX       8U
#define KEYMAP_REPLAY_MAX       16U
#define KEYMAP_COMBO_BUF_MAX    4U
#define KEYMAP_MACRO_HELD_MAX   6U

typedef enum {
    KEYMAP_EV_PRESS = 1U,
    KEYMAP_EV_RELEASE = 2U,
    KEYMAP_EV_TAP_PRESS = 3U,
    KEYMAP_EV_TAP_RELEASE = 4U
} keymap_ev_type_t;

typedef struct {
    uint8_t type;
    uint8_t r;
    uint8_t c;
    uint16_t kc;
    uint32_t ts_ms;
} keymap_ev_t;

typedef struct {
    uint16_t kc;
    uint8_t mods;
    uint32_t expire_ms;
    bool active;
} keymap_pending_tap_t;

typedef struct {
    uint8_t r;
    uint8_t c;
    uint16_t kc;
    uint32_t ts_ms;
    bool released;
} keymap_combo_entry_t;

typedef struct {
    bool active;
    bool pressed;
    bool interrupted_wait_rel;
    uint8_t count;
    uint8_t r;
    uint8_t c;
    uint16_t resolved_kc;
    uint32_t start_ms;
} keymap_td_runtime_t;

typedef struct {
    uint16_t prev_mat[MATRIX_ROWS];
    uint16_t phys_prev[MATRIX_ROWS];
    uint16_t swallow[MATRIX_ROWS];
    uint16_t vmat[MATRIX_ROWS];
    uint16_t latched_kc[MATRIX_ROWS][MATRIX_COLS];
    uint32_t press_ms[MATRIX_ROWS][MATRIX_COLS];
    uint32_t phys_press_ms[MATRIX_ROWS][MATRIX_COLS];
    uint32_t press_seq_key[MATRIX_ROWS][MATRIX_COLS];
    uint32_t press_seq;
    uint16_t tap_used[MATRIX_ROWS];
    uint16_t hold_active[MATRIX_ROWS];
    uint16_t hold_other_seen[MATRIX_ROWS];
    uint16_t th_nested_down[MATRIX_ROWS];
    keymap_ev_t th_buf[KEYMAP_TH_BUF_MAX];
    uint8_t th_buf_len;
    uint8_t th_r;
    uint8_t th_c;
    bool th_pending;
    keymap_ev_t replay[KEYMAP_REPLAY_MAX];
    uint8_t replay_head;
    uint8_t replay_count;
    uint16_t replay_tap_kc;
    uint8_t base_layer;
    uint8_t tg_mask;
    keymap_pending_tap_t taps[KEYMAP_MAX_PENDING_TAPS];
    uint16_t combo_raw_prev[MATRIX_ROWS];
    uint16_t combo_passed[MATRIX_ROWS];
    uint16_t combo_suppressed[MATRIX_ROWS];
    uint16_t combo_trig_mask[NV_COMBO_COUNT][MATRIX_ROWS];
    bool combo_active[NV_COMBO_COUNT];
    bool combo_just_fired[NV_COMBO_COUNT];
    int8_t combo_pending_exact;
    keymap_combo_entry_t combo_buf[KEYMAP_COMBO_BUF_MAX];
    uint8_t combo_buf_len;
    uint32_t combo_start_ms;
    keymap_td_runtime_t td[NV_TAP_DANCE_COUNT];
    bool td_just_resolved[NV_TAP_DANCE_COUNT];
    bool macro_active;
    bool macro_releasing_tap;
    bool macro_waiting_delay;
    uint16_t macro_pos;
    uint32_t macro_wait_until_ms;
    uint8_t macro_mods;
    uint8_t macro_held[KEYMAP_MACRO_HELD_MAX];
    uint16_t macro_tap_kc;
    uint8_t macro_tap_mods;
    uint16_t last_sent_kc;
    uint8_t last_sent_mods;
    uint16_t alt_repeat_active_kc;
    bool alt_repeat_held;
} keymap_state_t;

typedef struct {
    uint8_t mods;
    uint8_t keys[6];
    uint8_t nkro_bits[KEYMAP_NKRO_BYTES];
    uint16_t consumer_usage;
    uint16_t system_usage;
    uint16_t action_event;
    bool nkro_active;
    bool progress_tick;
} keymap_output_t;

void keymap_state_init(keymap_state_t *st);
void keymap_state_reset_keys(keymap_state_t *st);
void keymap_state_swallow_held(keymap_state_t *st, const mtkb60ble_nv_config_t *cfg, const uint16_t mat[MATRIX_ROWS]);
uint16_t keymap_resolve_key(const mtkb60ble_nv_config_t *cfg, uint8_t layer_mask, uint8_t r, uint8_t c);
void keymap_process_matrix(
    const mtkb60ble_nv_config_t *cfg,
    const uint16_t mat[MATRIX_ROWS],
    uint32_t now_ms,
    keymap_state_t *st,
    keymap_output_t *out
);
bool keymap_has_pending_work(const keymap_state_t *st);
bool keymap_check_unlock_combo(const uint16_t mat[MATRIX_ROWS]);
void keymap_get_unlock_wake_masks(uint8_t *row_mask, uint16_t *col_mask);
bool keymap_unlock_wake_held(const uint16_t mat[MATRIX_ROWS]);
bool keymap_find_key_pos(const mtkb60ble_nv_config_t *cfg, uint16_t kc, uint8_t *out_r, uint8_t *out_c);
bool keymap_kc_physically_held(const mtkb60ble_nv_config_t *cfg, const uint16_t mat[MATRIX_ROWS], uint16_t kc);
#define KEYMAP_BOOT_HOLD_MS 3000UL
typedef struct {
    uint8_t state;
    uint32_t start_ms;
} keymap_boot_hold_t;
bool keymap_boot_hold_step(keymap_boot_hold_t *h, bool pressed_edge, bool held, uint32_t now_ms);
void keymap_boot_hold_cancel(keymap_boot_hold_t *h);
bool keymap_boot_hold_armed(const keymap_boot_hold_t *h);

#endif
