#include "protocol/vial_hid.h"
#if ENABLE_VIAL
#include "protocol/vial_def.h"
#endif
#include <string.h>

static bool s_unlocked = false;
static bool s_unlock_in_progress = false;
static bool s_unlock_hold_active = false;
static uint8_t s_unlock_counter = VIAL_UNLOCK_COUNTER_MAX;
static uint32_t s_unlock_hold_start_ms = 0UL;
static uint32_t s_unlock_last_poll_ms = 0UL;
static uint32_t s_last_priv_ms = 0UL;
#if ENABLE_VIA
static bool s_local_hold_active = false;
static bool s_local_need_release = false;
static uint32_t s_local_hold_start_ms = 0UL;
#endif

static void write_u16_be(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8U);
    p[1] = (uint8_t)(v & 0xFFU);
}

static uint16_t read_u16_be(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8U) | (uint16_t)p[1]);
}

static void write_u32_be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24U);
    p[1] = (uint8_t)((v >> 16U) & 0xFFU);
    p[2] = (uint8_t)((v >> 8U) & 0xFFU);
    p[3] = (uint8_t)(v & 0xFFU);
}

static void write_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)(v >> 8U);
}

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8U));
}

static void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8U) & 0xFFU);
    p[2] = (uint8_t)((v >> 16U) & 0xFFU);
    p[3] = (uint8_t)((v >> 24U) & 0xFFU);
}

#if ENABLE_VIAL
static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8U)
         | ((uint32_t)p[2] << 16U)
         | ((uint32_t)p[3] << 24U);
}
#endif

static bool ble_cmd_allowed(uint8_t cmd) {
    return cmd == 0x04U || cmd == 0x07U || cmd == 0x08U || cmd == 0x09U || cmd == 0x0AU;
}

static bool is_locked_forbidden_kc(uint16_t kc) {
    return (!s_unlocked) && (kc == 0x7C00U || kc == 0x7C03U);
}

#if ENABLE_VIAL
static bool dynamic_entry_has_forbidden(uint8_t op, const uint8_t *buf) {
    if (s_unlocked) {
        return false;
    }
    switch (op) {
        case 0x02U: {
            vial_tap_dance_t td;
            memcpy(&td, buf, sizeof(td));
            return is_locked_forbidden_kc(td.on_tap)
                || is_locked_forbidden_kc(td.on_hold)
                || is_locked_forbidden_kc(td.on_double_tap)
                || is_locked_forbidden_kc(td.on_tap_hold);
        }
        case 0x04U: {
            vial_combo_t cmb;
            uint8_t i;
            memcpy(&cmb, buf, sizeof(cmb));
            if (is_locked_forbidden_kc(cmb.output)) {
                return true;
            }
            for (i = 0U; i < 4U; ++i) {
                if (is_locked_forbidden_kc(cmb.keys[i])) {
                    return true;
                }
            }
            return false;
        }
        case 0x06U: {
            vial_key_override_t ko;
            memcpy(&ko, buf, sizeof(ko));
            return is_locked_forbidden_kc(ko.trigger) || is_locked_forbidden_kc(ko.replacement);
        }
        case 0x08U: {
            vial_alt_repeat_t ar;
            memcpy(&ar, buf, sizeof(ar));
            return is_locked_forbidden_kc(ar.keycode) || is_locked_forbidden_kc(ar.alt_keycode);
        }
        default:
            return false;
    }
}
#endif

static bool unlock_combo_held(const vial_telemetry_view_t *view) {
    bool k0 = (view->matrix_bits[UNLOCK_ROW_0] & (uint16_t)(1U << UNLOCK_COL_0)) != 0U;
    bool k1 = (view->matrix_bits[UNLOCK_ROW_1] & (uint16_t)(1U << UNLOCK_COL_1)) != 0U;

    return k0 && k1;
}

static void unlock_now(uint32_t now_ms) {
    s_unlocked = true;
    s_unlock_in_progress = false;
    s_unlock_hold_active = false;
    s_unlock_counter = 0U;
    s_last_priv_ms = now_ms;
}

static void refresh_unlock_activity(uint32_t now_ms) {
    if (s_unlocked) {
        s_last_priv_ms = now_ms;
    }
}

void vial_hid_init(void) {
    s_unlocked = false;
    s_unlock_in_progress = false;
    s_unlock_hold_active = false;
    s_unlock_counter = VIAL_UNLOCK_COUNTER_MAX;
    s_unlock_hold_start_ms = 0UL;
    s_unlock_last_poll_ms = 0UL;
    s_last_priv_ms = 0UL;
#if ENABLE_VIA
    s_local_hold_active = false;
    s_local_need_release = false;
    s_local_hold_start_ms = 0UL;
#endif
}

void vial_hid_force_lock(void) {
    s_unlocked = false;
    s_unlock_in_progress = false;
    s_unlock_hold_active = false;
    s_unlock_counter = VIAL_UNLOCK_COUNTER_MAX;
#if ENABLE_VIA
    s_local_hold_active = false;
    s_local_need_release = true;
#endif
}

#if ENABLE_VIA
static bool exact_unlock_chord_held(const uint16_t matrix_bits[MATRIX_ROWS]) {
    uint16_t expected[MATRIX_ROWS];
    uint8_t r;

    memset(expected, 0, sizeof(expected));
    expected[UNLOCK_ROW_0] |= (uint16_t)(1U << UNLOCK_COL_0);
    expected[UNLOCK_ROW_1] |= (uint16_t)(1U << UNLOCK_COL_1);
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (matrix_bits[r] != expected[r]) {
            return false;
        }
    }
    return true;
}

uint8_t vial_hid_poll_local_unlock(const uint16_t matrix_bits[MATRIX_ROWS], bool usb_allowed, uint32_t now_ms) {
    bool any_unlock_key;
    bool exact;

    vial_hid_tick(now_ms);
    if (matrix_bits == 0) {
        s_local_hold_active = false;
        return 0U;
    }
    any_unlock_key = ((matrix_bits[UNLOCK_ROW_0] & (uint16_t)(1U << UNLOCK_COL_0)) != 0U)
                  || ((matrix_bits[UNLOCK_ROW_1] & (uint16_t)(1U << UNLOCK_COL_1)) != 0U);
    if (!any_unlock_key) {
        s_local_need_release = false;
    }
    exact = exact_unlock_chord_held(matrix_bits);
    if (!usb_allowed || !exact || s_unlocked || s_local_need_release) {
        s_local_hold_active = false;
        return 0U;
    }
    if (!s_local_hold_active) {
        s_local_hold_active = true;
        s_local_hold_start_ms = now_ms;
        return VIAL_LOCAL_UNLOCK_CHORD_STARTED;
    }
    if ((now_ms - s_local_hold_start_ms) >= VIAL_UNLOCK_HOLD_MS) {
        unlock_now(now_ms);
        s_local_hold_active = false;
        s_local_need_release = true;
        return VIAL_LOCAL_UNLOCK_TRIGGERED;
    }
    return 0U;
}
#endif

void vial_hid_tick(uint32_t now_ms) {
    if (s_unlocked && ((now_ms - s_last_priv_ms) >= VIAL_UNLOCK_TIMEOUT_MS)) {
        vial_hid_force_lock();
    }
    if (s_unlock_in_progress && ((now_ms - s_unlock_last_poll_ms) >= VIAL_UNLOCK_ATTEMPT_TIMEOUT_MS)) {
        s_unlock_in_progress = false;
        s_unlock_hold_active = false;
        s_unlock_counter = VIAL_UNLOCK_COUNTER_MAX;
    }
}

bool vial_hid_is_unlocked(void) {
    return s_unlocked;
}

bool vial_hid_is_unlocked_at(uint32_t now_ms) {
    vial_hid_tick(now_ms);
    return s_unlocked;
}

#if ENABLE_VIAL
static void handle_qmk_settings(
    uint8_t sub,
    const uint8_t rx[32],
    uint8_t tx[32],
    mtkb60ble_nv_config_t *nv_cfg,
    vial_actions_t *actions
) {
    static const uint16_t qsids[6] = { 1U, 2U, 7U, 8U, 21U, 22U };
    uint16_t arg = read_u16_le(&rx[2]);
    uint8_t i;

    if (sub == 0x09U) {
        uint8_t out_cnt = 0U;
        memset(tx, 0xFF, 32U);
        for (i = 0U; i < 6U; ++i) {
            if (qsids[i] > arg && out_cnt < 15U) {
                write_u16_le(&tx[out_cnt * 2U], qsids[i]);
                out_cnt++;
            }
        }
        return;
    }

    if (sub == 0x0AU) {
        memset(tx, 0, 32U);
        switch (arg) {
            case 1U:  tx[1] = nv_cfg->qsid_01_grave_esc; return;
            case 2U:  write_u16_le(&tx[1], nv_cfg->qsid_02_combo_term_ms); return;
            case 7U:  write_u16_le(&tx[1], nv_cfg->qsid_07_tapping_term_ms); return;
            case 8U:  tx[1] = nv_cfg->qsid_08_taphold_flags; return;
            case 21U: write_u32_le(&tx[1], nv_cfg->qsid_21_magic); return;
            case 22U: tx[1] = nv_cfg->qsid_22_permissive_hold; return;
            default:  tx[0] = 0xFFU; return;
        }
    }

    if (sub == 0x0BU) {
        memset(tx, 0, 32U);
        switch (arg) {
            case 1U:
                nv_cfg->qsid_01_grave_esc = rx[4];
                break;
            case 2U:
                nv_cfg->qsid_02_combo_term_ms = read_u16_le(&rx[4]);
                break;
            case 7U:
                nv_cfg->qsid_07_tapping_term_ms = read_u16_le(&rx[4]);
                break;
            case 8U:
                nv_cfg->qsid_08_taphold_flags = rx[4];
                nv_cfg->qsid_22_permissive_hold = (rx[4] & 0x01U) ? 1U : 0U;
                break;
            case 21U:
                nv_cfg->qsid_21_magic = read_u32_le(&rx[4]);
                break;
            case 22U:
                nv_cfg->qsid_22_permissive_hold = (rx[4] != 0U) ? 1U : 0U;
                if (nv_cfg->qsid_22_permissive_hold != 0U) {
                    nv_cfg->qsid_08_taphold_flags |= 0x01U;
                } else {
                    nv_cfg->qsid_08_taphold_flags &= (uint8_t)~0x01U;
                }
                break;
            default:
                tx[0] = 0xFFU;
                return;
        }
        actions->req_save_nv = true;
        return;
    }

    if (sub == 0x0CU) {
        nv_cfg->qsid_01_grave_esc = 0U;
        nv_cfg->qsid_02_combo_term_ms = NV_DEFAULT_COMBO_TERM;
        nv_cfg->qsid_07_tapping_term_ms = NV_DEFAULT_TAP_TERM;
        nv_cfg->qsid_08_taphold_flags = 0U;
        nv_cfg->qsid_21_magic = NV_DEFAULT_MAGIC_FLAGS;
        nv_cfg->qsid_22_permissive_hold = 0U;
        actions->req_save_nv = true;
        memset(tx, 0, 32U);
    }
}

static bool ko_replacement_supported(uint16_t kc) {
    if (kc == 0x0000U || (kc >= 0x0004U && kc <= 0x00C2U) || (kc >= 0x00E0U && kc <= 0x00E7U)) {
        return true;
    }
    if (kc == 0x7C16U || (kc >= 0x7E0AU && kc <= 0x7E10U)) {
        return true;
    }
    if (kc >= 0x0100U && kc <= 0x1FFFU) {
        uint8_t low = (uint8_t)(kc & 0xFFU);
        return (low >= 0x04U && low <= 0xA4U) || (low >= 0xE0U && low <= 0xE7U);
    }
    return false;
}

static void handle_dynamic_entry(
    const uint8_t rx[32],
    uint8_t tx[32],
    mtkb60ble_nv_config_t *nv_cfg,
    uint32_t now_ms,
    vial_actions_t *actions
) {
    uint8_t op = rx[2];
    uint8_t idx = rx[3];

    memset(tx, 0, 32U);
    switch (op) {
        case 0x00U:
            tx[0] = NV_TAP_DANCE_COUNT;
            tx[1] = NV_COMBO_COUNT;
            tx[2] = NV_KEY_OVERRIDE_COUNT;
            tx[3] = NV_ALT_REPEAT_COUNT;
            tx[31] = 0x00U;
            return;
        case 0x01U:
            if (idx >= NV_TAP_DANCE_COUNT) { tx[0] = 0xFFU; return; }
            memcpy(&tx[1], &nv_cfg->tap_dances[idx], sizeof(vial_tap_dance_t));
            return;
        case 0x02U:
            if (idx >= NV_TAP_DANCE_COUNT || dynamic_entry_has_forbidden(op, &rx[4])) { tx[0] = 0xFFU; return; }
            refresh_unlock_activity(now_ms);
            memcpy(&nv_cfg->tap_dances[idx], &rx[4], sizeof(vial_tap_dance_t));
            actions->req_save_nv_deferred = true;
            return;
        case 0x03U:
            if (idx >= NV_COMBO_COUNT) { tx[0] = 0xFFU; return; }
            memcpy(&tx[1], &nv_cfg->combos[idx], sizeof(vial_combo_t));
            return;
        case 0x04U:
            if (idx >= NV_COMBO_COUNT || dynamic_entry_has_forbidden(op, &rx[4])) { tx[0] = 0xFFU; return; }
            refresh_unlock_activity(now_ms);
            memcpy(&nv_cfg->combos[idx], &rx[4], sizeof(vial_combo_t));
            actions->req_save_nv_deferred = true;
            return;
        case 0x05U:
            if (idx >= NV_KEY_OVERRIDE_COUNT) { tx[0] = 0xFFU; return; }
            memcpy(&tx[1], &nv_cfg->key_overrides[idx], sizeof(vial_key_override_t));
            return;
        case 0x06U: {
            vial_key_override_t ko;
            memcpy(&ko, &rx[4], sizeof(ko));
            if (idx >= NV_KEY_OVERRIDE_COUNT || !ko_replacement_supported(ko.replacement) || dynamic_entry_has_forbidden(op, &rx[4])) { tx[0] = 0xFFU; return; }
            refresh_unlock_activity(now_ms);
            nv_cfg->key_overrides[idx] = ko;
            actions->req_save_nv_deferred = true;
            return;
        }
        case 0x07U:
            if (idx >= NV_ALT_REPEAT_COUNT) { tx[0] = 0xFFU; return; }
            memcpy(&tx[1], &nv_cfg->alt_repeats[idx], sizeof(vial_alt_repeat_t));
            return;
        case 0x08U:
            if (idx >= NV_ALT_REPEAT_COUNT || dynamic_entry_has_forbidden(op, &rx[4])) { tx[0] = 0xFFU; return; }
            refresh_unlock_activity(now_ms);
            memcpy(&nv_cfg->alt_repeats[idx], &rx[4], sizeof(vial_alt_repeat_t));
            actions->req_save_nv_deferred = true;
            return;
        default:
            tx[0] = 0xFFU;
            return;
    }
}
#endif

static void handle_vial_cmd(
    const uint8_t rx[32],
    uint8_t tx[32],
    mtkb60ble_nv_config_t *nv_cfg,
    const vial_telemetry_view_t *view,
    vial_actions_t *actions
) {
#if ENABLE_VIAL
    static const uint8_t s_vial_uid[8] = VIAL_UID_BYTES;
#endif
    uint8_t sub = rx[1];

#if !ENABLE_VIAL
    (void)nv_cfg;
    (void)actions;
#endif

    switch (sub) {
#if ENABLE_VIAL
        case 0x00U:
            memset(tx, 0, 32U);
            write_u32_le(&tx[0], VIAL_PROTOCOL_VER);
            memcpy(&tx[4], s_vial_uid, 8U);
            return;
        case 0x01U:
            memset(tx, 0, 32U);
            write_u32_le(&tx[0], VIAL_DEF_XZ_LEN);
            return;
        case 0x02U: {
            uint32_t blk = read_u32_le(&rx[2]);
            uint32_t max_blk = ((uint32_t)VIAL_DEF_XZ_LEN + 31UL) / 32UL;
            memset(tx, 0, 32U);
            if (blk < max_blk) {
                uint32_t off = blk * 32UL;
                uint32_t rem = (uint32_t)VIAL_DEF_XZ_LEN - off;
                uint32_t n = (rem > 32UL) ? 32UL : rem;
                memcpy(tx, &vial_def_xz[off], n);
            }
            return;
        }
        case 0x03U:
        case 0x04U:
            memset(tx, 0, 32U);
            return;
#endif
        case 0x05U:
            memset(tx, 0xFF, 32U);
            tx[0] = s_unlocked ? 1U : 0U;
            tx[1] = s_unlock_in_progress ? 1U : 0U;
            tx[2] = UNLOCK_ROW_0;
            tx[3] = UNLOCK_COL_0;
            tx[4] = UNLOCK_ROW_1;
            tx[5] = UNLOCK_COL_1;
            return;
        case 0x06U:
            if (!s_unlocked) {
                s_unlock_in_progress = true;
                s_unlock_hold_active = false;
                s_unlock_counter = VIAL_UNLOCK_COUNTER_MAX;
                s_unlock_hold_start_ms = view->uptime_ms;
                s_unlock_last_poll_ms = view->uptime_ms;
            }
            memset(tx, 0, 32U);
            tx[0] = s_unlocked ? 1U : 0U;
            tx[1] = s_unlock_in_progress ? 1U : 0U;
            tx[2] = s_unlock_counter;
            return;
        case 0x07U:
            if (!s_unlocked && s_unlock_in_progress) {
                s_unlock_last_poll_ms = view->uptime_ms;
                if (unlock_combo_held(view)) {
                    if (!s_unlock_hold_active) {
                        s_unlock_hold_active = true;
                        s_unlock_hold_start_ms = view->uptime_ms;
                        s_unlock_counter = VIAL_UNLOCK_COUNTER_MAX;
                    } else {
                        uint32_t elapsed = view->uptime_ms - s_unlock_hold_start_ms;
                        if (elapsed >= VIAL_UNLOCK_HOLD_MS) {
                            unlock_now(view->uptime_ms);
                        } else {
                            uint32_t rem = VIAL_UNLOCK_HOLD_MS - elapsed;
                            s_unlock_counter = (uint8_t)((rem + 99UL) / 100UL);
                        }
                    }
                } else {
                    s_unlock_hold_active = false;
                    s_unlock_counter = VIAL_UNLOCK_COUNTER_MAX;
                }
            }
            memset(tx, 0, 32U);
            tx[0] = s_unlocked ? 1U : 0U;
            tx[1] = s_unlock_in_progress ? 1U : 0U;
            tx[2] = s_unlock_counter;
            return;
        case 0x08U:
            vial_hid_force_lock();
            memset(tx, 0, 32U);
            return;
#if ENABLE_VIAL
        case 0x09U:
        case 0x0AU:
        case 0x0BU:
        case 0x0CU:
            handle_qmk_settings(sub, rx, tx, nv_cfg, actions);
            return;
        case 0x0DU:
            handle_dynamic_entry(rx, tx, nv_cfg, view->uptime_ms, actions);
            return;
#endif
        default:
            memset(tx, 0xFF, 32U);
            return;
    }
}

static bool ble_name_allowed(const uint8_t *name, uint8_t len) {
    uint8_t i;

    if (len > BLE_BRIDGE_NAME_MAX) {
        return false;
    }
    for (i = 0U; i < len; ++i) {
        if (name[i] < 0x20U || name[i] == 0x7FU || name[i] > 0xF4U) {
            return false;
        }
    }
    return true;
}

static bool handle_radio_cmd(
    const uint8_t rx[32],
    uint8_t tx[32],
    const power_save_ctx_t *pwr,
    const vial_telemetry_view_t *view,
    vial_actions_t *actions
) {
    bool open = view->radio != 0 && view->radio->state == (uint8_t)RADIO_LINK_OPEN;

    switch (rx[2]) {
        case VIAL_RADIO_POLL:
            if (view->radio != 0) {
                tx[3] = view->radio->state;
                tx[4] = view->radio->answer_type;
                tx[5] = view->radio->answer_len;
                memcpy(&tx[6], view->radio->answer, RADIO_LINK_ANSWER_MAX);
            }
            tx[22] = view->radio_info_known ? 1U : 0U;
            memcpy(&tx[23], view->radio_info, BLE_BRIDGE_RADIO_INFO_LEN);
            break;
        case VIAL_RADIO_INFO:
        case VIAL_RADIO_CLOSE:
            break;
        case VIAL_RADIO_OPEN:
        case VIAL_RADIO_CONFIRM:
            if (!s_unlocked || !pwr->usb_vbus_present) {
                return false;
            }
            refresh_unlock_activity(view->uptime_ms);
            break;
        case VIAL_RADIO_SEND:
            if (!s_unlocked || !open || rx[4] > RADIO_LINK_PAYLOAD_MAX) {
                return false;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->radio_type = rx[3];
            actions->radio_len = rx[4];
            memcpy(actions->radio_payload, &rx[5], rx[4]);
            break;
        default:
            return false;
    }
    actions->radio_op = rx[2];
    return true;
}

static void handle_vendor_cmd(
    const uint8_t rx[32],
    uint8_t tx[32],
    mtkb60ble_nv_config_t *nv_cfg,
    const power_save_ctx_t *pwr,
    const vial_telemetry_view_t *view,
    vial_actions_t *actions
) {
    uint8_t sub = rx[1];

    memset(tx, 0, 32U);
    tx[0] = 0xFDU;
    tx[1] = sub;
    tx[2] = 0x00U;

    switch (sub) {
        case 0x01U: {
            uint8_t flags = (pwr->usb_vbus_present ? 0x01U : 0U)
                          | (pwr->active_is_usb ? 0x02U : 0U)
                          | (pwr->wk_pin_high ? 0x04U : 0U)
                          | (pwr->usb_suspended ? 0x08U : 0U)
                          | (pwr->ble_reconnecting ? 0x10U : 0U)
                          | (s_unlocked ? 0x20U : 0U);
            uint16_t ds_u16 = (pwr->deep_sleep_count > 0xFFFFUL) ? 0xFFFFU : (uint16_t)pwr->deep_sleep_count;
            uint16_t fs_u16 = (pwr->forced_sleep_count > 0xFFFFUL) ? 0xFFFFU : (uint16_t)pwr->forced_sleep_count;
            tx[3] = (uint8_t)pwr->state;
            tx[4] = flags;
            tx[5] = (uint8_t)pwr->override;
            tx[6] = (uint8_t)view->sysclk_mhz;
            tx[7] = nv_cfg->led_flags;
            tx[8] = pwr->last_wake_src;
            tx[9] = (uint8_t)view->nv_slots_used;
            write_u16_le(&tx[10], nv_cfg->light_stop_ms);
            write_u16_le(&tx[12], nv_cfg->deep_sleep_sec);
            write_u16_le(&tx[14], nv_cfg->ble_wake_ms);
            write_u32_le(&tx[16], pwr->stop_count);
            write_u16_le(&tx[20], ds_u16);
            write_u16_le(&tx[22], fs_u16);
            write_u32_le(&tx[24], view->ble_tx_frames);
            write_u32_le(&tx[28], view->uart_rx_total);
            return;
        }
        case 0x02U:
            if (rx[2] == 0xFFU) {
                tx[3] = (uint8_t)pwr->override;
                tx[4] = pwr->active_is_usb ? 1U : 0U;
                return;
            }
            if (!s_unlocked || rx[2] > (uint8_t)TRANSPORT_FORCE_BLE) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->req_set_override = true;
            actions->override_val = rx[2];
            tx[3] = rx[2];
            tx[4] = pwr->active_is_usb ? 1U : 0U;
            return;
        case 0x03U: {
            uint16_t ls = read_u16_le(&rx[2]);
            uint16_t ds = read_u16_le(&rx[4]);
            uint16_t bw = read_u16_le(&rx[6]);
            uint8_t lf = rx[8];
            uint8_t db = rx[9];
            uint8_t dbf = rx[10];

            if (ls == 0xFFFFU && ds == 0xFFFFU) {
                write_u16_le(&tx[3], nv_cfg->light_stop_ms);
                write_u16_le(&tx[5], nv_cfg->deep_sleep_sec);
                write_u16_le(&tx[7], nv_cfg->ble_wake_ms);
                tx[9] = nv_cfg->led_flags;
                tx[10] = nv_cfg->debounce_ms;
                tx[11] = nv_cfg->debounce_flags;
                write_u16_le(&tx[12], nv_cfg->slow_idle_sec);
                return;
            }
            if (!s_unlocked) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            if (ls < 10U || ls > 60000U || bw > 500U || db < 1U || db > 20U) {
                tx[0] = 0xFFU;
                return;
            }
            nv_cfg->light_stop_ms = ls;
            nv_cfg->deep_sleep_sec = ds;
            nv_cfg->ble_wake_ms = bw;
            nv_cfg->led_flags = lf & 0x07U;
            nv_cfg->debounce_ms = db;
            nv_cfg->debounce_flags = dbf & 0x01U;
            actions->req_save_nv = true;
            write_u16_le(&tx[3], nv_cfg->light_stop_ms);
            write_u16_le(&tx[5], nv_cfg->deep_sleep_sec);
            write_u16_le(&tx[7], nv_cfg->ble_wake_ms);
            tx[9] = nv_cfg->led_flags;
            tx[10] = nv_cfg->debounce_ms;
            tx[11] = nv_cfg->debounce_flags;
            write_u16_le(&tx[12], nv_cfg->slow_idle_sec);
            return;
        }
        case 0x04U:
            if (!s_unlocked) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            if (!ble_cmd_allowed(rx[2])) {
                tx[0] = 0xFFU;
                return;
            }
            actions->req_ble_cmd = true;
            actions->ble_cmd = rx[2];
            tx[3] = rx[2];
            return;
        case 0x05U:
#ifdef DEBUG_SYNTH_KEY
            if (!s_unlocked) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->req_synth_key = true;
            actions->synth_mods = rx[2];
            actions->synth_kc = rx[3];
            actions->synth_ms = read_u16_le(&rx[4]);
            if (actions->synth_ms == 0U || actions->synth_ms > 5000U) {
                actions->synth_ms = 20U;
            }
            tx[3] = actions->synth_mods;
            tx[4] = actions->synth_kc;
            write_u16_le(&tx[5], actions->synth_ms);
#else
            tx[0] = 0xFFU;
#endif
            return;
        case 0x06U: {
            uint8_t n = (view->uart_last_rx_len <= 16U) ? view->uart_last_rx_len : 16U;
            tx[3] = n;
            memcpy(&tx[4], view->uart_last_rx, n);
            write_u32_le(&tx[20], pwr->spurious_wake_count);
            write_u32_le(&tx[24], pwr->soft_lock_count);
            return;
        }
        case 0x07U:
            if (!s_unlocked || (rx[2] != 1U && rx[2] != 2U)) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->req_soft_lock = rx[2];
            tx[3] = rx[2];
            return;
        case 0x08U:
            if (rx[2] == 1U) {
                actions->req_batt_sample = true;
            }
            tx[3] = view->batt_pct;
            tx[4] = view->last_ble_tx_pct;
            tx[5] = view->batt_calibrated ? 1U : 0U;
            write_u16_le(&tx[6], view->batt_vdda_mv);
            write_u16_le(&tx[8], view->batt_vref_raw);
            write_u32_le(&tx[10], view->batt_sample_count);
            write_u16_le(&tx[14], view->nv_slots_used);
            return;
        case 0x09U:
            write_u32_le(&tx[3], view->fault.magic_consec);
            write_u32_le(&tx[7], view->fault.ipsr);
            write_u32_le(&tx[11], view->fault.pc);
            write_u32_le(&tx[15], view->fault.total_count);
            return;
        case 0x0AU: {
            uint16_t dur = read_u16_le(&rx[3]);
            if (!s_unlocked || (rx[2] & 0x03U) == 0U || (rx[2] & (uint8_t)~0x03U) != 0U || dur == 0U || dur > 5000U) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->req_led_test = true;
            actions->led_test_mask = rx[2] & 0x03U;
            actions->led_test_ms = dur;
            tx[3] = actions->led_test_mask;
            write_u16_le(&tx[4], dur);
            return;
        }
        case 0x0CU:
            if (!s_unlocked) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->req_batt_sample = true;
            write_u16_le(&tx[3], view->batt_vdda_mv);
            write_u16_le(&tx[5], view->batt_vref_raw);
            tx[7] = view->batt_pct;
            return;
        case 0x10U: {
            size_t hlen = strlen(FW_GIT_HASH);
            if (hlen > 8U) {
                hlen = 8U;
            }
            tx[3] = FW_VERSION_MAJOR;
            tx[4] = FW_VERSION_MINOR;
            tx[5] = FW_VERSION_PATCH;
            memcpy(&tx[6], FW_GIT_HASH, hlen);
            write_u16_le(&tx[14], USB_BCD_DEVICE);
            return;
        }
        case 0x11U:
            if (rx[2] == 0xFFU) {
                tx[3] = ENABLE_VIA ? NV_HOST_VIA : NV_HOST_VIAL;
                return;
            }
            tx[0] = 0xFFU;
            return;
        case 0x12U:
            if (rx[2] == 0xFFU) {
                tx[3] = view->ble_name_known ? 1U : 0U;
                if (view->ble_name_known) {
                    memcpy(&tx[4], view->ble_name, BLE_BRIDGE_NAME_MAX);
                }
                return;
            }
            if (rx[2] == BLE_BRIDGE_NAME_OP_SET) {
                if (!s_unlocked || !ble_name_allowed(&rx[4], rx[3])) {
                    tx[0] = 0xFFU;
                    return;
                }
                refresh_unlock_activity(view->uptime_ms);
                memcpy(actions->ble_name, &rx[4], rx[3]);
            } else if (rx[2] != BLE_BRIDGE_NAME_OP_READ) {
                tx[0] = 0xFFU;
                return;
            }
            actions->req_ble_name = true;
            actions->ble_name_op = rx[2];
            return;
        case 0x13U:
            if (!handle_radio_cmd(rx, tx, pwr, view, actions)) {
                tx[0] = 0xFFU;
            }
            return;
        case 0xB0U:
            if (!s_unlocked) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->req_bootloader = true;
            return;
        case 0xB1U:
            if (!s_unlocked) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->req_reboot = true;
            return;
        default:
            tx[0] = 0xFFU;
            return;
    }
}

void vial_hid_process_packet(
    const uint8_t rx[32],
    uint8_t tx[32],
    mtkb60ble_nv_config_t *nv_cfg,
    const power_save_ctx_t *pwr,
    const vial_telemetry_view_t *view,
    vial_actions_t *actions
) {
    vial_telemetry_view_t empty_view;
    power_save_ctx_t empty_pwr;

    if (rx == 0 || tx == 0 || nv_cfg == 0 || actions == 0) {
        return;
    }
    if (view == 0) {
        memset(&empty_view, 0, sizeof(empty_view));
        view = &empty_view;
    }
    if (pwr == 0) {
        memset(&empty_pwr, 0, sizeof(empty_pwr));
        pwr = &empty_pwr;
    }

    memset(actions, 0, sizeof(*actions));
    actions->radio_op = VIAL_RADIO_NONE;
    vial_hid_tick(view->uptime_ms);
    memcpy(tx, rx, 32U);

    switch (rx[0]) {
        case 0x01U:
            write_u16_be(
                &tx[1],
                ENABLE_VIA ? VIA_PROTO_VIA_MODE : VIA_PROTO_VIAL_MODE
            );
            return;
        case 0x02U:
            if (rx[1] == 0x01U) {
                write_u32_be(&tx[2], view->uptime_ms);
            } else if (rx[1] == 0x02U) {
                write_u32_be(&tx[2], (uint32_t)nv_cfg->layout_options);
            } else if (rx[1] == 0x03U) {
                uint8_t r;
                if (!s_unlocked) {
                    tx[0] = 0xFFU;
                    return;
                }
                refresh_unlock_activity(view->uptime_ms);
#if ENABLE_VIA
                {
                    uint8_t start_r = rx[2];
                    uint8_t out_i = 3U;
                    for (r = start_r; r < MATRIX_ROWS && (out_i + 1U) < 32U; ++r) {
                        write_u16_be(&tx[out_i], view->matrix_bits[r]);
                        out_i = (uint8_t)(out_i + 2U);
                    }
                }
#else
                for (r = 0U; r < MATRIX_ROWS; ++r) {
                    write_u16_be(&tx[2U + (r * 2U)], view->matrix_bits[r]);
                }
#endif
            } else if (rx[1] == 0x04U) {
                write_u32_be(&tx[2], FW_VERSION_U32);
            } else if (rx[1] == 0x06U) {
                tx[2] = 0x08U;
            } else {
                tx[0] = 0xFFU;
            }
            return;
        case 0x03U:
            if (rx[1] == 0x02U) {
                nv_cfg->layout_options = read_u16_be(&rx[4]);
                actions->req_save_nv = true;
            } else if (rx[1] == 0x05U) {
                actions->req_identify = true;
            } else {
                tx[0] = 0xFFU;
            }
            return;
        case 0x04U:
            if (rx[1] >= KEYMAP_LAYERS || rx[2] >= MATRIX_ROWS || rx[3] >= MATRIX_COLS) {
                tx[0] = 0xFFU;
                return;
            }
            write_u16_be(&tx[4], nv_cfg->keymap[rx[1]][rx[2]][rx[3]]);
            return;
        case 0x05U: {
            uint16_t kc;
            if (rx[1] >= KEYMAP_LAYERS || rx[2] >= MATRIX_ROWS || rx[3] >= MATRIX_COLS) {
                tx[0] = 0xFFU;
                return;
            }
            kc = read_u16_be(&rx[4]);
            if (is_locked_forbidden_kc(kc)) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            nv_cfg->keymap[rx[1]][rx[2]][rx[3]] = kc;
            actions->req_save_nv = true;
            return;
        }
        case 0x06U: {
            mtkb60ble_nv_config_t def;
            flash_store_fill_defaults(&def);
            memcpy(nv_cfg->keymap, def.keymap, sizeof(nv_cfg->keymap));
            actions->req_save_nv = true;
            return;
        }
        case 0x0AU:
            if (!s_unlocked) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->req_factory_reset = true;
            return;
        case 0x0BU:
            if (!s_unlocked) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            actions->req_bootloader = true;
            return;
        case 0x0CU:
            tx[1] = NV_MACRO_COUNT;
            return;
        case 0x0DU:
            write_u16_be(&tx[1], NV_MACRO_BUF_SIZE);
            return;
        case 0x0EU: {
            uint16_t off = read_u16_be(&rx[1]);
            uint8_t sz = rx[3];
            if (sz > 28U || ((uint32_t)off + sz) > NV_MACRO_BUF_SIZE) {
                tx[0] = 0xFFU;
                return;
            }
            memcpy(&tx[4], &nv_cfg->macro_buf[off], sz);
            return;
        }
        case 0x0FU: {
            uint16_t off = read_u16_be(&rx[1]);
            uint8_t sz = rx[3];
            if (!s_unlocked || sz > 28U || ((uint32_t)off + sz) > NV_MACRO_BUF_SIZE) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            memcpy(&nv_cfg->macro_buf[off], &rx[4], sz);
            actions->req_save_nv_deferred = true;
            return;
        }
        case 0x10U:
            if (!s_unlocked) {
                tx[0] = 0xFFU;
                return;
            }
            refresh_unlock_activity(view->uptime_ms);
            memset(nv_cfg->macro_buf, 0, NV_MACRO_BUF_SIZE);
            actions->req_save_nv = true;
            return;
        case 0x11U:
            tx[1] = KEYMAP_LAYERS;
            return;
        case 0x12U: {
            uint16_t off = read_u16_be(&rx[1]);
            uint8_t sz = rx[3];
            uint8_t i;
            if (sz > 28U || ((uint32_t)off + sz) > NV_KEYMAP_BYTES) {
                tx[0] = 0xFFU;
                return;
            }
            for (i = 0U; i < sz; ++i) {
                uint16_t byte_pos = (uint16_t)(off + i);
                uint16_t key_idx = byte_pos / 2U;
                uint16_t l = key_idx / (MATRIX_ROWS * MATRIX_COLS);
                uint16_t rem = key_idx % (MATRIX_ROWS * MATRIX_COLS);
                uint16_t r = rem / MATRIX_COLS;
                uint16_t c = rem % MATRIX_COLS;
                uint16_t kc = nv_cfg->keymap[l][r][c];
                tx[4U + i] = ((byte_pos & 1U) == 0U) ? (uint8_t)(kc >> 8U) : (uint8_t)(kc & 0xFFU);
            }
            return;
        }
        case 0x13U: {
            uint16_t off = read_u16_be(&rx[1]);
            uint8_t sz = rx[3];
            uint8_t i;
            uint16_t stage[15];
            uint16_t base_kidx;

            if (sz > 28U || ((uint32_t)off + sz) > NV_KEYMAP_BYTES) {
                tx[0] = 0xFFU;
                return;
            }
            base_kidx = off / 2U;
            for (i = 0U; i < 15U && (uint16_t)(base_kidx + i) < (NV_KEYMAP_BYTES / 2U); ++i) {
                uint16_t kidx = (uint16_t)(base_kidx + i);
                uint16_t l = kidx / (MATRIX_ROWS * MATRIX_COLS);
                uint16_t rem = kidx % (MATRIX_ROWS * MATRIX_COLS);
                stage[i] = nv_cfg->keymap[l][rem / MATRIX_COLS][rem % MATRIX_COLS];
            }
            for (i = 0U; i < sz; ++i) {
                uint16_t byte_pos = (uint16_t)(off + i);
                uint16_t slot = (uint16_t)((byte_pos / 2U) - base_kidx);
                if ((byte_pos & 1U) == 0U) {
                    stage[slot] = (uint16_t)((stage[slot] & 0x00FFU) | ((uint16_t)rx[4U + i] << 8U));
                } else {
                    stage[slot] = (uint16_t)((stage[slot] & 0xFF00U) | (uint16_t)rx[4U + i]);
                }
            }
            if (!s_unlocked) {
                uint16_t end_kidx = (sz == 0U) ? base_kidx : (uint16_t)((off + sz - 1U) / 2U);
                for (i = 0U; i <= (uint8_t)(end_kidx - base_kidx); ++i) {
                    if (is_locked_forbidden_kc(stage[i])) {
                        tx[0] = 0xFFU;
                        return;
                    }
                }
            }
            refresh_unlock_activity(view->uptime_ms);
            for (i = 0U; i < 15U && (uint16_t)(base_kidx + i) < (NV_KEYMAP_BYTES / 2U); ++i) {
                uint16_t kidx = (uint16_t)(base_kidx + i);
                uint16_t l = kidx / (MATRIX_ROWS * MATRIX_COLS);
                uint16_t rem = kidx % (MATRIX_ROWS * MATRIX_COLS);
                nv_cfg->keymap[l][rem / MATRIX_COLS][rem % MATRIX_COLS] = stage[i];
            }
            actions->req_save_nv_deferred = true;
            return;
        }
        case 0xFDU:
            handle_vendor_cmd(rx, tx, nv_cfg, pwr, view, actions);
            return;
        case 0xFEU:
            handle_vial_cmd(rx, tx, nv_cfg, view, actions);
            return;
        default:
            tx[0] = 0xFFU;
            return;
    }
}
