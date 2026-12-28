# `firmware/common/stm32/src/keyboard/keymap.c` & `keymap.h`

## Purpose
Core 5-layer (`L0..L4`) deterministic QMK-equivalent keymap evaluator consuming live `mtkb60ble_nv_config_t` pointers, with `KC_TRANSPARENT` fallthrough, press-time keycode latching, Mod-Tap / Layer-Tap decision buffer + physical-order replay queue, true Permissive Hold (`QSID 8 bit0` / `QSID 22`), Retro Tapping, non-blocking Macro Player (`0x7700..0x7707`), 4-way Tap Dance (`0x5700..0x5707`), Chord Combos (`qsid_02_combo_term_ms`), Key Overrides, Alt Repeat (`0x7C7A`), dual 6KRO + `21 B` (168-bit) NKRO (`QSID 21 bit7`), macOS shortcuts, `USER00..18` (`0x7E05` permanent no-op), and `Space + U` Soft-Lock detection.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `KC_NO`, `KC_TRANSPARENT`, `KC_A`, `KC_ENTER`, `KC_ESC`, `KC_BSPC`, `KC_TAB`, `KC_SPACE`, `KC_GRAVE`, `KC_CAPS` | Constants | Basic QMK/HID keycodes (`0x0000..0x0039`) |
| `KC_LCTRL`, `KC_LSHIFT`, `KC_LALT`, `KC_LGUI`, `KC_RCTRL`, `KC_RSHIFT`, `KC_RALT`, `KC_RGUI` | Constants | Standard USB modifier keycodes (`0x00E0..0x00E7`) |
| `QK_MODS_MIN`, `QK_MODS_MAX`, `QK_MOD_TAP_MIN`, `QK_MOD_TAP_MAX`, `QK_LAYER_TAP_MIN`, `QK_LAYER_TAP_MAX` | Constants | QMK mod-masked (`0x0100..0x1FFF`), `MT` (`0x2000..0x3FFF`), `LT` (`0x4000..0x4FFF`) ranges |
| `QK_TO_BASE`, `QK_MO_BASE`, `QK_DF_BASE`, `QK_TG_BASE`, `QK_TAP_DANCE_MIN`, `QK_TAP_DANCE_MAX`, `QK_MACRO_MIN`, `QK_MACRO_MAX` | Constants | Layer switching (`0x52xx`), Tap Dance (`0x5700..0x5707`), Macro (`0x7700..0x7707`) ranges |
| `QK_BOOT`, `QK_CLEAR_EEPROM`, `QK_GRAVE_ESC`, `QK_REPEAT`, `QK_ALT_REPEAT` | Constants | Bootloader jump (`0x7C00`), NV reset (`0x7C03`), Grave Escape (`0x7C16`), Repeat (`0x7C79`), Alt Repeat (`0x7C7A`) |
| `KC_USER_BT_CH1`, `KC_USER_BT_CH2`, `KC_USER_BT_CH3`, `KC_USER_RF_24G`, `KC_USER_BT_UNPAIR`, `KC_USER_RSVD_05`, `KC_USER_SOFT_LOCK`, `KC_USER_BATT_Q`, `KC_USER_MODE_TOG`, `KC_USER_BT_PAIR` | Constants | `0x7E00..0x7E09` radio/lock/transport actions (`0x7E05` permanent no-op replacing radio DFU) |
| `KC_USER_MAC_MCTL`, `KC_USER_MAC_LPAD`, `KC_USER_MAC_SPOT`, `KC_USER_MAC_DICT`, `KC_USER_MAC_DND`, `KC_USER_MAC_LOCK`, `KC_USER_MAC_SHOT`, `KC_USER_HOST_TOG`, `KC_USER_NKRO_TOG` | Constants | `0x7E0A..0x7E12` macOS shortcuts, reserved no-op (`KC_USER_HOST_TOG`, replaced by build-time Vial/VIA selection), and NKRO toggle |
| `QK_MT`, `QK_LT`, `QK_MO`, `QK_TG`, `QK_TO`, `QK_DF` | Macros | Keycode builder helper macros |
| `KEYMAP_MAX_PENDING_TAPS`, `KEYMAP_TAP_HOLD_MS`, `KEYMAP_NKRO_BYTES`, `KEYMAP_TH_BUF_MAX`, `KEYMAP_REPLAY_MAX`, `KEYMAP_COMBO_BUF_MAX`, `KEYMAP_MACRO_HELD_MAX` | Constants | `4U`, `15UL`, `21U` (`0x00..0xA7`), `8U` undecided tap-hold event buffer, `16U` replay queue, `4U` chord combo buffer, `6U` held macro keys |
| `keymap_ev_type_t` | `enum` | `KEYMAP_EV_PRESS`, `KEYMAP_EV_RELEASE`, `KEYMAP_EV_TAP_PRESS`, `KEYMAP_EV_TAP_RELEASE` |
| `keymap_ev_t` | `struct` | `{ type, r, c, uint16_t kc, ts_ms }` timestamped press/release or 16-bit synthetic tap event |
| `keymap_pending_tap_t` | `struct` | `{ uint16_t kc, mods, expire_ms, active }` `15 ms` standalone 16-bit tap pulse slot (5th rapid tap evicts oldest slot) |
| `keymap_combo_entry_t` | `struct` | `{ r, c, kc, ts_ms, released }` buffered combo candidate key edge |
| `keymap_td_runtime_t` | `struct` | Per-slot Tap Dance runtime state (`active, pressed, interrupted_wait_rel, count, r, c, resolved_kc, start_ms`) |
| `keymap_state_t` | `struct` | Full latch/tap-hold/replay state plus combo chord buffer (`combo_raw_prev`, `combo_passed`, `combo_suppressed`, `combo_trig_mask`, `combo_active`, `combo_just_fired`, `combo_pending_exact`, `combo_buf`), Tap Dance slots (`td[8]`, `td_just_resolved`), non-blocking Macro player (`macro_*`), and Alt Repeat memory (`last_sent_kc`, `last_sent_mods`, `alt_repeat_*`) |
| `keymap_output_t` | `struct` | `{ mods, keys[6], nkro_bits[21], consumer_usage, system_usage, action_event, nkro_active, progress_tick }` |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `keymap_state_init` | `(keymap_state_t *st) -> void` | Clears the `swallow` mask. Resets latches, tap-hold buffer, replay queue, combo/TD/macro/repeat states, and layer stack to Layer 0. |
| `keymap_state_reset_keys` | `(keymap_state_t *st) -> void` | Does NOT clear `swallow`. Clears active pressed latches, undecided tap-hold buffer, replay queue, combos, active macro/TDs, and pending taps on transport switch or Soft-Lock. |
| `keymap_resolve_key` | `(const mtkb60ble_nv_config_t *cfg, uint8_t layer_mask, uint8_t r, uint8_t c) -> uint16_t` | Scans active layers highest-to-lowest skipping `KC_TRANSPARENT`. |
| `keymap_state_swallow_held` | `(keymap_state_t *st, const mtkb60ble_nv_config_t *cfg, const uint16_t mat[5]) -> void` | ORs the currently held matrix bits into `swallow`, except layer positions: a position whose key in any layer is MO/TG/TO/DF, or a layer-tap currently held as its layer (`hold_active`). Layer keys stay live so a held Fn keeps its layer; action and normal keys are swallowed so they cannot re-fire (`AUD-140`). Called only after the `KC_USER_MODE_TOG` toggle and the stuck-key release in `main.c`. Not called on USB resume, remote wake, VBUS change or BLE wake. |
| `keymap_process_matrix` | `(const mtkb60ble_nv_config_t *cfg, const uint16_t mat[5], uint32_t now_ms, keymap_state_t *st, keymap_output_t *out) -> void` | Drops swallowed keys first (`swallow &= mat`; masked matrix used for combos, tap-hold, layers and outputs), then evaluates momentary-layer-aware `combo_pre_process` chord buffering (deferring shorter exact matches that are prefixes of longer combos until `qsid_02_combo_term_ms`, routing layer/action/macro/consumer/basic outputs), tap-hold/Permissive Hold/Retro Tapping replay, interrupting & 4-way Vial Tap Dance (finishing pending dance taps into `replay` before interrupting key presses, with Vial fallback taps and full layer/action/consumer/basic routing), non-blocking Vial v2 Macros (`ASCII` incl. `0x08/0x1B/0x7F`, `SS_TAP/DOWN/UP/DELAY`, 16-bit ext `> 0xFF00` decoding + safe validation), Key Overrides (testing strictly highest active layer bit, skipping unsupported legacy replacements cleanly without dropping the trigger key, restricting `QK_MODS` replacement low byte to `0x04..0xC2` / `0xE0..0xE7`, and emitting un-truncated supported 16-bit replacements via `emit_kc_body`), Alt Repeat (`0x7C7A` enforcing `allowed_mods` on all matches, `bit0` default fallback, recording `last_sent_kc` across direct/tap/TD/combo/macro paths), Grave Escape (`QSID 1`), Consumer/System/macOS keys, and both 6KRO + `21 B` NKRO (`QSID 21 bit7`). |
| `keymap_has_pending_work` | `(const keymap_state_t *st) -> bool` | Returns `true` while any `th_pending`, replay event, pending combo buffer, active Tap Dance timer, Macro playback, or tap pulse remains active. |
| `keymap_check_unlock_combo` | `(const uint16_t mat[5]) -> bool` | Returns `true` when `U` `(1,7)` and Space at any of `(4,3)`, `(4,7)`, `(4,8)` are pressed; `(4,6)` alone does not count (`AUD-158`). |
| `keymap_get_unlock_wake_masks` | `(uint8_t *row_mask, uint16_t *col_mask) -> void` | Outputs bitmasks for Soft-Lock masked STOP wakeup: rows `{1,4}`, cols `{3,7,8}` (`0x0188`). The wake covers whole row/column crossings, so other keys on them also wake the chip (`AUD-158`). |
| `keymap_unlock_wake_held` | `(const uint16_t mat[5]) -> bool` | True when any position inside the wake masks is held (`AUD-158`). `main.c` sets `crushed_unlock_row` from it when the combo is not complete, so a held non-unlock key backs off instead of looping awake. |
| `keymap_find_key_pos` | `(const mtkb60ble_nv_config_t *cfg, uint16_t kc, uint8_t *out_r, uint8_t *out_c) -> bool` | Locates first matching keycode coordinates. |

## Hardware Registers & Notes
- Pure host-testable C11 with zero hardware register dependencies.
- **VIA build runtime parity (`ENABLE_VIA=1`)**: Vial-only dynamic engines (`km_combo_pre_process`, `QK_TAP_DANCE_MIN..MAX`, `km_apply_key_override`, `km_resolve_alt_repeat`) and Vial-only QSIDs (`qsid_01_grave_esc`, `qsid_02_combo_term_ms`, `qsid_07_tapping_term_ms` -> `NV_DEFAULT_TAP_TERM`, `qsid_08_taphold_flags`/`qsid_22_permissive_hold` -> `0`/`false`) are gated off at compile time under `#if ENABLE_VIAL`. `MT`/`LT`, Vial v2 macros, layer keys, plain `QK_REPEAT`, and `qsid_21_magic` (`NKRO_TOG`) remain active; NV storage layout is unchanged so Vial entries survive Vial <-> VIA flashes unless factory-reset.
- `qsid_08_taphold_flags` / `qsid_22_permissive_hold`: `bit0` (`0x01`) = QMK Permissive Hold, `bit2` (`0x04`) = Force Hold on `th_buf` overflow, `bit3` (`0x08`) = Retro Tapping.
- `qsid_21_magic`: `bit7` (`0x80`) enables `21 B` NKRO reports; bits `0..6` and `8..31` are stored losslessly in NV for WebHID UI persistence without runtime keymap transforms.
- `QK_GRAVE_ESC` (`QSID 1` `qsid_01_grave_esc`): Shift (`0x22`) or GUI (`0x88`) — combined mask `0xAA` — converts `KC_ESC` (`0x29`) to `KC_GRAVE` (`0x35`), unless overridden by `bit0` Alt (`0x44`), `bit1` Ctrl (`0x11`), `bit2` GUI (`0x88`), `bit3` Shift (`0x22`).
- `6KRO` overflow fills `keys[0..5]` with `0x01` while `nkro_bits[21]` carries keys `0x00..0xA7`.
- Pending tap queue holds up to 4 concurrent `15 ms` standalone 16-bit tap pulses; pushing a 5th active tap overwrites the slot with the earliest `expire_ms`.
- Modded keycodes (`AUD-101`/`AUD-102`): `qk_mods_hid_mask()` adds the base modifier bit when a `QK_MODS` base is `0xE0..0xE7` (e.g. `LCTL(KC_LSFT)` `0x01E1` -> Ctrl+Shift), used by `emit_kc_mods` and Key Override replacements; a `QK_MODS` base `0xA5..0xC2` (e.g. `LSFT(KC_VOLU)` `0x02A9`) emits its mods plus the System/Consumer usage, matching QMK.

## AUD-140..146 additions

| Symbol | Signature / value | Purpose |
| --- | --- | --- |
| `keymap_state_t.swallow[5]` | per-row mask | Held matrix bits ignored by `keymap_process_matrix` until physically released (`AUD-140`). |
| `keymap_state_swallow_held` | `(keymap_state_t *st, const mtkb60ble_nv_config_t *cfg, const uint16_t mat[5]) -> void` | ORs held non-layer bits into `swallow`; called from `main.c` after mode toggle, stuck-key release and BT1-3/PAIR key path (`AUD-140`). |
| `keymap_kc_physically_held` | `(const mtkb60ble_nv_config_t *cfg, const uint16_t mat[5], uint16_t kc) -> bool` | True when a held matrix position maps to `kc` on any layer (used for the QK_BOOT hold). |
| `keymap_boot_hold_t` | `{ uint8_t state; uint32_t start_ms; }` | QK_BOOT hold: 0 idle, 1 armed, 2 spent until release. |
| `KEYMAP_BOOT_HOLD_MS` | `3000UL` | Hold before the Vial-unlocked bootloader jump (`AUD-145`). |
| `keymap_boot_hold_step` | `(keymap_boot_hold_t *h, bool pressed_edge, bool held, uint32_t now_ms) -> bool` | Returns true once at 3000 ms; release or key-state reset cancels; no retry until release. |
| `keymap_boot_hold_cancel` | `(keymap_boot_hold_t *h) -> void` | Cancels an armed hold (called on transport switch and stuck-key release). |
| `keymap_boot_hold_armed` | `(const keymap_boot_hold_t *h) -> bool` | True while armed; `main.c` keeps the MCU out of STOP. |

- `KC_USER_MAC_DND` routes to `out->system_usage = 0x009B` (Generic Desktop System) with the system sequence rule; `MCTL`/`LPAD`/`SPOT`/`DICT` stay Consumer (`AUD-141`).

## Internal split (`keymap_internal.h`)
`keymap.c` was split by feature. Former `static` helpers are now `km_*` functions declared in `src/keyboard/keymap_internal.h`, which only `keymap*.c` files include. Behavior is unchanged; only names gained the `km_` prefix.

| File | Concern |
| --- | --- |
| `keymap.c` | Public API, state init/reset, layer resolution, `keymap_process_matrix` |
| `keymap_codes.c` | QMK to HID code tables (modifiers, consumer, system, ASCII) |
| `keymap_report.c` | Report building, tap queue, last-sent tracking, `emit_kc_*` |
| `keymap_taphold.c` | Replay queue, tap-hold buffer and decision |
| `keymap_tapdance.c` | Tap Dance runtime |
| `keymap_combo.c` | Combo matching and buffering |
| `keymap_override.c` | Key Overrides and Alt Repeat |
| `keymap_macro.c` | Vial macro player |

| Function | Signature | File |
| --- | --- | --- |
| `km_mod5_to_hid_mask` | `(uint8_t mod5) -> uint8_t` | `keymap_codes.c` |
| `km_qk_mods_hid_mask` | `(uint16_t kc) -> uint8_t` | `keymap_codes.c` |
| `km_consumer_qmk_to_hid` | `(uint8_t qmk_kc) -> uint16_t` | `keymap_codes.c` |
| `km_system_qmk_to_hid` | `(uint8_t qmk_kc) -> uint16_t` | `keymap_codes.c` |
| `km_ascii_to_hid` | `(uint8_t ch, uint8_t *kc_out, uint8_t *mods_out) -> bool` | `keymap_codes.c` |
| `km_add_hid_key` | `(keymap_output_t *out, uint8_t kc, uint8_t *key_count) -> void` | `keymap_report.c` |
| `km_record_last_sent` | `(keymap_state_t *st, uint16_t kc, uint8_t mods) -> void` | `keymap_tapdance.c` |
| `km_queue_tap` | `(keymap_state_t *st, uint16_t kc, uint8_t mods, uint32_t now_ms) -> void` | `keymap_taphold.c` |
| `km_clear_per_key_state` | `(keymap_state_t *st) -> void` | `keymap.c` |
| `km_cfg_tapping_term` | `(const mtkb60ble_nv_config_t *cfg) -> uint16_t` | `keymap.c` |
| `km_cfg_taphold_flags` | `(const mtkb60ble_nv_config_t *cfg) -> uint8_t` | `keymap.c` |
| `km_cfg_permissive_hold` | `(const mtkb60ble_nv_config_t *cfg) -> bool` | `keymap.c` |
| `km_cfg_nkro_enabled` | `(const mtkb60ble_nv_config_t *cfg) -> bool` | `keymap.c` |
| `km_clear_output` | `(keymap_output_t *out, bool nkro_active) -> void` | `keymap_report.c` |
| `km_build_layer_mask` | `(const keymap_state_t *st, uint8_t mo_mask) -> uint8_t` | `keymap.c` |
| `km_highest_active_layer_bit` | `(uint8_t layer_mask) -> uint16_t` | `keymap.c` |
| `km_is_layer_key` | `(uint16_t kc) -> bool` | `keymap.c` |
| `km_is_tap_hold_key` | `(uint16_t kc) -> bool` | `keymap.c` |
| `km_is_layer_position` | `(const mtkb60ble_nv_config_t *cfg, const keymap_state_t *st, uint8_t r, uint8_t c) -> bool` | `keymap.c` |
| `km_replay_push` | `(keymap_state_t *st, uint8_t type, uint8_t r, uint8_t c, uint16_t kc, uint32_t ts_ms) -> void` | `keymap_taphold.c` |
| `km_replay_push_front` | `(keymap_state_t *st, uint8_t type, uint8_t r, uint8_t c, uint16_t kc, uint32_t ts_ms) -> void` | `keymap_taphold.c` |
| `km_replay_peek_head` | `(const keymap_state_t *st, keymap_ev_t *ev) -> bool` | `keymap_taphold.c` |
| `km_replay_pop` | `(keymap_state_t *st, keymap_ev_t *ev) -> bool` | `keymap_taphold.c` |
| `km_th_buf_push` | `(keymap_state_t *st, uint8_t type, uint8_t r, uint8_t c, uint32_t ts_ms) -> void` | `keymap_taphold.c` |
| `km_start_th_pending` | `(keymap_state_t *st, uint8_t r, uint8_t c) -> void` | `keymap_taphold.c` |
| `km_mark_other_vmat_keys_seen` | `(keymap_state_t *st, uint8_t skip_r, uint8_t skip_c) -> void` | `keymap_taphold.c` |
| `km_apply_layer_key_press` | `(keymap_state_t *st, uint16_t kc, uint8_t *mo_mask) -> void` | `keymap_tapdance.c` |
| `km_record_action_event` | `(keymap_output_t *out, uint8_t *action_prio, uint16_t kc) -> void` | `keymap_tapdance.c` |
| `km_macro_find_start` | `(const mtkb60ble_nv_config_t *cfg, uint8_t id, uint16_t *start_out) -> bool` | `keymap_macro.c` |
| `km_macro_validate_kc16` | `(uint16_t kc16, uint8_t *mods_out, uint16_t *emit_kc_out) -> bool` | `keymap_macro.c` |
| `km_macro_hold_key` | `(keymap_state_t *st, uint8_t kc, uint8_t mods) -> void` | `keymap_macro.c` |
| `km_macro_release_key` | `(keymap_state_t *st, uint8_t kc, uint8_t mods) -> void` | `keymap_macro.c` |
| `km_macro_stop` | `(keymap_state_t *st) -> void` | `keymap_macro.c` |
| `km_macro_start` | `(const mtkb60ble_nv_config_t *cfg, keymap_state_t *st, uint8_t id) -> void` | `keymap_tapdance.c` |
| `km_macro_advance` | `(const mtkb60ble_nv_config_t *cfg, uint32_t now_ms, keymap_state_t *st, keymap_output_t *out) -> void` | `keymap_macro.c` |
| `km_resolve_alt_repeat` | `(const mtkb60ble_nv_config_t *cfg, const keymap_state_t *st) -> uint16_t` | `keymap_override.c` |
| `km_ko_mods_match` | `(uint8_t held, uint8_t req, bool one_mod) -> bool` | `keymap_override.c` |
| `km_ko_replacement_supported` | `(uint16_t kc) -> bool` | `keymap_override.c` |
| `km_apply_key_override` | `(const mtkb60ble_nv_config_t *cfg, uint8_t layer_mask, uint8_t held_mods, uint16_t kc, uint8_t *suppress_out, uint8_t *add_mods_out) -> uint16_t` | `keymap_override.c` |
| `km_combo_is_valid` | `(const vial_combo_t *cmb) -> bool` | `keymap_combo.c` |
| `km_combo_any_configured` | `(const mtkb60ble_nv_config_t *cfg) -> bool` | `keymap_combo.c` |
| `km_combo_key_count` | `(const vial_combo_t *cmb) -> uint8_t` | `keymap_combo.c` |
| `km_combo_contains_kc` | `(const vial_combo_t *cmb, uint16_t kc) -> bool` | `keymap_combo.c` |
| `km_combo_buf_is_distinct_subset` | `(const vial_combo_t *cmb, const keymap_combo_entry_t *buf, uint8_t len) -> bool` | `keymap_combo.c` |
| `km_combo_fire_pending_match` | `(const mtkb60ble_nv_config_t *cfg, keymap_state_t *st, keymap_output_t *out, uint8_t mci, uint8_t match_len, bool keep_as_active, uint32_t now_ms, const uint16_t mat_raw[MATRIX_ROWS]) -> void` | `keymap_combo.c` |
| `km_flush_combo_buf` | `(keymap_state_t *st, uint32_t now_ms, const uint16_t mat_raw[MATRIX_ROWS]) -> void` | `keymap_combo.c` |
| `km_combo_pre_process` | `(const mtkb60ble_nv_config_t *cfg, const uint16_t mat_raw[MATRIX_ROWS], uint32_t now_ms, uint8_t cur_layer, keymap_state_t *st, keymap_output_t *out, uint16_t mat_work[MATRIX_ROWS]) -> void` | `keymap_combo.c` |
| `km_td_has_other_pending` | `(const keymap_state_t *st, const uint16_t phys_press[MATRIX_ROWS]) -> bool` | `keymap_tapdance.c` |
| `km_td_push_replay_tap` | `(const mtkb60ble_nv_config_t *cfg, keymap_state_t *st, uint16_t kc, uint32_t now_ms) -> void` | `keymap_tapdance.c` |
| `km_td_interrupt_all_pending` | `(const mtkb60ble_nv_config_t *cfg, uint32_t now_ms, keymap_state_t *st) -> void` | `keymap_tapdance.c` |
| `km_td_emit_tap_or_double` | `(const mtkb60ble_nv_config_t *cfg, uint32_t now_ms, keymap_state_t *st, const vial_tap_dance_t *td_cfg, uint8_t count, keymap_output_t *out, uint8_t *action_prio) -> void` | `keymap_tapdance.c` |
| `km_td_tick_slots` | `(const mtkb60ble_nv_config_t *cfg, uint32_t now_ms, keymap_state_t *st, keymap_output_t *out, uint8_t *action_prio) -> void` | `keymap_tapdance.c` |
| `km_mo_mask_from_kc` | `(uint16_t kc, uint8_t *mo_mask) -> void` | `keymap.c` |
| `km_collect_vmat_mo_mask` | `(const mtkb60ble_nv_config_t *cfg, uint32_t now_ms, keymap_state_t *st) -> uint8_t` | `keymap.c` |
| `km_release_vmat_key` | `(const mtkb60ble_nv_config_t *cfg, uint32_t now_ms, keymap_state_t *st, uint8_t r, uint8_t c) -> void` | `keymap_taphold.c` |
| `km_enqueue_phys_edges_to_replay` | `(keymap_state_t *st, const uint16_t phys_press[MATRIX_ROWS], const uint16_t phys_rel[MATRIX_ROWS], uint32_t now_ms) -> void` | `keymap_taphold.c` |
| `km_feed_th_event` | `(const mtkb60ble_nv_config_t *cfg, keymap_state_t *st, const keymap_ev_t *ev, bool *th_rel, bool *nested_completed) -> void` | `keymap_taphold.c` |
| `km_evaluate_th_decision` | `(const mtkb60ble_nv_config_t *cfg, uint32_t eval_ms, uint32_t now_ms, keymap_state_t *st, bool th_rel, bool nested_completed, bool replay_prepend) -> void` | `keymap_taphold.c` |
| `km_latch_new_key_into_vmat` | `(const mtkb60ble_nv_config_t *cfg, uint8_t layer_mask, uint8_t r, uint8_t c, uint32_t press_ts, const uint16_t mat[MATRIX_ROWS], keymap_state_t *st, keymap_output_t *out, uint8_t *mo_mask, uint8_t *action_prio) -> bool` | `keymap.c` |
| `km_emit_kc_mods` | `(uint16_t kc, keymap_output_t *out) -> void` | `keymap_report.c` |
| `km_emit_kc_body` | `(const mtkb60ble_nv_config_t *cfg, uint8_t layer_mask, uint8_t base_mods, uint16_t kc, uint32_t seq, keymap_output_t *out, uint8_t *key_count, uint32_t *best_cons_seq, uint32_t *best_sys_seq, uint8_t *ko_suppress, uint8_t *ko_add_mods) -> void` | `keymap_report.c` |

Note (`AUD-188`): the 26 `km_*` helpers referenced inside only one `keymap*.c` file are narrowed to `static` file scope and omitted from `keymap_internal.h`.
