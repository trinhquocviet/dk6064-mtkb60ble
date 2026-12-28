#ifndef KEYBOARD_KEYMAP_INTERNAL_H
#define KEYBOARD_KEYMAP_INTERNAL_H

#include "keyboard/keymap.h"

uint8_t km_mod5_to_hid_mask(uint8_t mod5);
uint8_t km_qk_mods_hid_mask(uint16_t kc);
uint16_t km_consumer_qmk_to_hid(uint8_t qmk_kc);
uint16_t km_system_qmk_to_hid(uint8_t qmk_kc);
bool km_ascii_to_hid(uint8_t ch, uint8_t *kc_out, uint8_t *mods_out);
void km_add_hid_key(keymap_output_t *out, uint8_t kc, uint8_t *key_count);
void km_record_last_sent(keymap_state_t *st, uint16_t kc, uint8_t mods);
void km_queue_tap(keymap_state_t *st, uint16_t kc, uint8_t mods, uint32_t now_ms);
uint16_t km_cfg_tapping_term(const mtkb60ble_nv_config_t *cfg);
bool km_cfg_permissive_hold(const mtkb60ble_nv_config_t *cfg);
uint8_t km_cfg_taphold_flags(const mtkb60ble_nv_config_t *cfg);
void km_clear_output(keymap_output_t *out, bool nkro_active);
uint16_t km_highest_active_layer_bit(uint8_t layer_mask);
bool km_is_layer_key(uint16_t kc);
void km_replay_push(keymap_state_t *st, uint8_t type, uint8_t r, uint8_t c, uint16_t kc, uint32_t ts_ms);
bool km_replay_peek_head(const keymap_state_t *st, keymap_ev_t *ev);
bool km_replay_pop(keymap_state_t *st, keymap_ev_t *ev);
void km_start_th_pending(keymap_state_t *st, uint8_t r, uint8_t c);
void km_mark_other_vmat_keys_seen(keymap_state_t *st, uint8_t skip_r, uint8_t skip_c);
void km_apply_layer_key_press(keymap_state_t *st, uint16_t kc, uint8_t *mo_mask);
void km_record_action_event(keymap_output_t *out, uint8_t *action_prio, uint16_t kc);
void km_macro_start(const mtkb60ble_nv_config_t *cfg, keymap_state_t *st, uint8_t id);
void km_macro_advance(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t now_ms,
    keymap_state_t *st,
    keymap_output_t *out
);

uint16_t km_resolve_alt_repeat(const mtkb60ble_nv_config_t *cfg, const keymap_state_t *st);
uint16_t km_apply_key_override(
    const mtkb60ble_nv_config_t *cfg,
    uint8_t layer_mask,
    uint8_t held_mods,
    uint16_t kc,
    uint8_t *suppress_out,
    uint8_t *add_mods_out
);


void km_combo_pre_process(
    const mtkb60ble_nv_config_t *cfg,
    const uint16_t mat_raw[MATRIX_ROWS],
    uint32_t now_ms,
    uint8_t cur_layer,
    keymap_state_t *st,
    keymap_output_t *out,
    uint16_t mat_work[MATRIX_ROWS]
);

bool km_td_has_other_pending(const keymap_state_t *st, const uint16_t phys_press[MATRIX_ROWS]);
void km_td_interrupt_all_pending(const mtkb60ble_nv_config_t *cfg, uint32_t now_ms, keymap_state_t *st);

void km_td_tick_slots(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t now_ms,
    keymap_state_t *st,
    keymap_output_t *out,
    uint8_t *action_prio
);


void km_release_vmat_key(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t now_ms,
    keymap_state_t *st,
    uint8_t r,
    uint8_t c
);

void km_enqueue_phys_edges_to_replay(
    keymap_state_t *st,
    const uint16_t phys_press[MATRIX_ROWS],
    const uint16_t phys_rel[MATRIX_ROWS],
    uint32_t now_ms
);

void km_feed_th_event(
    const mtkb60ble_nv_config_t *cfg,
    keymap_state_t *st,
    const keymap_ev_t *ev,
    bool *th_rel,
    bool *nested_completed
);

void km_evaluate_th_decision(
    const mtkb60ble_nv_config_t *cfg,
    uint32_t eval_ms,
    uint32_t now_ms,
    keymap_state_t *st,
    bool th_rel,
    bool nested_completed,
    bool replay_prepend
);


void km_emit_kc_mods(uint16_t kc, keymap_output_t *out);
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
);


#endif
