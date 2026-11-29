#include "protocol/vial_hid.h"
#include "keyboard/keymap.h"
#include "protocol/ble_bridge.h"
#include "protocol/vial_def.h"
#include "version.h"
#include <string.h>

#define VIA_PROTO_VERSION_VIAL 0x0009U
#define VIA_PROTO_VERSION_VIA  0x000DU
#define VIA_KEYCODES_VERSION   0x00000008UL
#define VIAL_PROTO_VERSION     6UL /* same as stock firmware: vial-gui uses keycodes_v6 */
#define KEYMAP_BYTE_SIZE       (KEYMAP_LAYERS * MATRIX_ROWS * MATRIX_COLS * 2U)

static void write_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void write_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint16_t read_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint16_t keymap_get_by_byte_offset(const mtkb60ble_nv_config_t *cfg, uint16_t byte_idx) {
    uint16_t slot = byte_idx / 2U;
    uint16_t layer = slot / (MATRIX_ROWS * MATRIX_COLS);
    uint16_t rem = slot % (MATRIX_ROWS * MATRIX_COLS);
    uint16_t row = rem / MATRIX_COLS;
    uint16_t col = rem % MATRIX_COLS;
    if (layer >= KEYMAP_LAYERS) return 0U;
    return cfg->keymap[layer][row][col];
}

static void keymap_set_by_byte_offset(mtkb60ble_nv_config_t *cfg, uint16_t byte_idx, uint16_t val) {
    uint16_t slot = byte_idx / 2U;
    uint16_t layer = slot / (MATRIX_ROWS * MATRIX_COLS);
    uint16_t rem = slot % (MATRIX_ROWS * MATRIX_COLS);
    uint16_t row = rem / MATRIX_COLS;
    uint16_t col = rem % MATRIX_COLS;
    if (layer < KEYMAP_LAYERS) {
        cfg->keymap[layer][row][col] = val;
    }
}

static bool is_allowed_ble_cmd(uint8_t cmd) {
    return cmd == BLE_CMD_UNPAIR || cmd == BLE_CMD_CH1 ||
           cmd == BLE_CMD_CH2 || cmd == BLE_CMD_CH3 || cmd == BLE_CMD_24G;
}

static void handle_vial(const uint8_t rx[32], uint8_t tx[32]) {
    static const uint8_t vial_uid[8] = VIAL_KEYBOARD_UID_BYTES;
    uint8_t sub = rx[1];

    switch (sub) {
        case 0x00U: /* VIAL_GET_KEYBOARD_ID */
            memset(tx, 0, 32U);
            write_le32(&tx[0], VIAL_PROTO_VERSION);
            memcpy(&tx[4], vial_uid, 8U);
            break;

        case 0x01U: /* VIAL_GET_SIZE */
            memset(tx, 0, 32U);
            write_le32(&tx[0], VIAL_DEF_XZ_LEN);
            break;

        case 0x02U: { /* VIAL_GET_DEF */
            uint32_t blk = (uint32_t)rx[2] | ((uint32_t)rx[3] << 8) |
                           ((uint32_t)rx[4] << 16) | ((uint32_t)rx[5] << 24);
            uint32_t off = blk * 32U;
            memset(tx, 0, 32U);
            if (off < VIAL_DEF_XZ_LEN) {
                uint32_t avail = VIAL_DEF_XZ_LEN - off;
                if (avail > 32U) avail = 32U;
                memcpy(tx, &vial_def_xz[off], avail);
            }
            break;
        }

        case 0x05U: /* VIAL_GET_UNLOCK_STATUS: unlocked=1, in_progress=0 */
            memset(tx, 0xFF, 32U);
            tx[0] = 0x01U;
            tx[1] = 0x00U;
            break;

        case 0x06U:
        case 0x07U:
            memset(tx, 0, 32U);
            tx[0] = 0x01U;
            break;

        case 0x09U: /* VIAL_QMK_SETTINGS_QUERY: return all-0xFF so Vial does not hang */
            memset(tx, 0xFF, 32U);
            break;

        case 0x0AU:
        case 0x0BU:
            memset(tx, 0, 32U);
            tx[0] = 0x01U;
            break;

        case 0x0DU: /* VIAL_DYNAMIC_ENTRY_OP */
            memset(tx, 0, 32U);
            if (rx[2] != 0x00U) {
                tx[0] = 0x01U;
            }
            break;

        default:
            memset(tx, 0, 32U);
            break;
    }
}

static void handle_vendor_0xfd(const uint8_t rx[32],
                               uint8_t tx[32],
                               mtkb60ble_nv_config_t *nv_cfg,
                               const power_save_ctx_t *pwr,
                               const vial_telemetry_view_t *view,
                               vial_actions_t *actions) {
    uint8_t sub = rx[1];
    memset(tx, 0, 32U);
    tx[0] = 0xFDU;
    tx[1] = sub;

    switch (sub) {
        case 0x01U: {
            tx[2] = 1U;
            tx[3] = (uint8_t)pwr->state;
            tx[4] = pwr->usb_vbus_present ? 1U : 0U;
            tx[5] = pwr->active_is_usb ? 1U : 0U;
            tx[6] = (uint8_t)pwr->override_mode;
            tx[7] = view->wk_pin ? 1U : 0U;
            tx[8] = view->sysclk_mhz;
            tx[9] = nv_cfg->led_flags;
            write_le16(&tx[10], nv_cfg->light_stop_ms);
            write_le16(&tx[12], nv_cfg->deep_sleep_sec);
            write_le16(&tx[14], nv_cfg->ble_wake_ms);
            write_le32(&tx[16], pwr->stop_count);
            write_le32(&tx[20], pwr->deep_sleep_count);
            write_le32(&tx[24], view->ble_tx_frames);
            write_le16(&tx[28], (uint16_t)(view->uart_rx_total & 0xFFFFU));
            tx[30] = (uint8_t)(view->nv_slots_used & 0xFFU);
            tx[31] = (uint8_t)(pwr->last_wake_src & 0xFFU);
            break;
        }

        case 0x02U:
            if (rx[2] <= 2U) {
                actions->has_override_cmd = true;
                actions->override_cmd = rx[2];
                tx[2] = 0x00U;
                tx[3] = rx[2];
            } else {
                tx[2] = 0xFFU;
            }
            break;

        case 0x03U: {
            uint16_t light_ms = read_le16(&rx[2]);
            uint16_t deep_sec = read_le16(&rx[4]);
            uint16_t wake_ms = read_le16(&rx[6]);
            uint8_t led_flags = rx[8];
            if (light_ms >= 10U && light_ms <= 60000U) {
                nv_cfg->light_stop_ms = light_ms;
            }
            nv_cfg->deep_sleep_sec = deep_sec;
            if (wake_ms <= 500U) {
                nv_cfg->ble_wake_ms = wake_ms;
            }
            nv_cfg->led_flags = led_flags;
            actions->req_save_nv = true;
            tx[2] = 0x00U;
            write_le16(&tx[3], nv_cfg->light_stop_ms);
            write_le16(&tx[5], nv_cfg->deep_sleep_sec);
            write_le16(&tx[7], nv_cfg->ble_wake_ms);
            tx[9] = nv_cfg->led_flags;
            break;
        }

        case 0x04U: /* Allowlisted BLE UART actions only; reject 0x0E RADIO_DFU and unknowns */
            if (is_allowed_ble_cmd(rx[2])) {
                actions->has_ble_cmd = true;
                actions->ble_cmd = rx[2];
                tx[2] = 0x00U;
                tx[3] = rx[2];
            } else {
                tx[2] = 0xFFU;
                tx[3] = rx[2];
            }
            break;

        case 0x05U:
            actions->has_test_key = true;
            actions->test_mods = rx[2];
            actions->test_keycode = rx[3];
            tx[2] = 0x00U;
            tx[3] = rx[2];
            tx[4] = rx[3];
            break;

        case 0x06U: {
            uint8_t n = view->last_rx_count;
            if (n > 16U) n = 16U;
            tx[2] = n;
            if (n > 0U) {
                memcpy(&tx[3], view->last_rx_bytes, n);
            }
            write_le32(&tx[20], view->uart_rx_total);
            write_le32(&tx[24], (pwr != NULL) ? pwr->spurious_wake_count : 0U);
            write_le32(&tx[28], (pwr != NULL) ? pwr->soft_lock_count : 0U);
            break;
        }

        case 0x07U:
            if (rx[2] <= 1U) {
                actions->has_soft_lock_cmd = true;
                actions->soft_lock_enable = (rx[2] == 1U);
                tx[2] = 0x00U;
                tx[3] = rx[2];
            } else {
                tx[2] = 0xFFU;
            }
            break;

        case 0x08U: { /* GET_BATTERY (17 B): trigger fresh burst when rx[2] != 0 */
            if (rx[2] != 0U && view->refresh_batt != NULL) {
                view->refresh_batt(rx[2]);
            }
            if (view->batt != NULL) {
                const adc_batt_state_t *b = view->batt;
                tx[2] = 0x00U;
                tx[3] = b->pct;
                write_le16(&tx[4], b->raw_adc);
                write_le16(&tx[6], b->vbat_mv);
                write_le16(&tx[8], b->vdda_mv);
                write_le16(&tx[10], b->vref_raw);
                write_le32(&tx[12], b->sample_count);
                tx[16] = b->last_ble_tx_pct;
            } else {
                tx[2] = 0xFFU;
            }
            break;
        }

        case 0x0AU:
            if (view->led_test != NULL) {
                view->led_test(rx[2], rx[3]);
                tx[2] = 0x00U;
            } else {
                tx[2] = 0xFFU;
            }
            break;

        case 0x0CU:
            if (view->adc_probe != NULL) {
                uint16_t o[3] = { 0U, 0U, 0U };
                view->adc_probe(rx[2], rx[3], o);
                tx[2] = 0x00U;
                write_le16(&tx[3], o[0]);
                write_le16(&tx[5], o[1]);
                write_le16(&tx[7], o[2]);
            } else {
                tx[2] = 0xFFU;
            }
            break;

        case 0x09U: { /* GET_FAULT: [2]=status [3..6]=BKP1R [7..10]=IPSR [11..14]=PC [15..18]=total */
            if (view->get_fault != NULL) {
                uint32_t bkp[4] = { 0U, 0U, 0U, 0U };
                view->get_fault(bkp);
                tx[2] = 0x00U;
                write_le32(&tx[3], bkp[0]);
                write_le32(&tx[7], bkp[1]);
                write_le32(&tx[11], bkp[2]);
                write_le32(&tx[15], bkp[3]);
            } else {
                tx[2] = 0xFFU;
            }
            break;
        }

        case 0x10U: { /* Firmware version & identity */
            uint32_t h = (uint32_t)FW_GIT_HASH;
            tx[2]  = 0x00U;
            tx[3]  = (uint8_t)FW_VERSION_MAJOR;
            tx[4]  = (uint8_t)FW_VERSION_MINOR;
            tx[5]  = (uint8_t)FW_VERSION_PATCH;
            tx[6]  = (uint8_t)MTKB60BLE_NV_VERSION;
            tx[7]  = (uint8_t)VIAL_PROTO_VERSION;
            tx[8]  = nv_cfg->host_mode;
            tx[9]  = (uint8_t)(h >> 24);
            tx[10] = (uint8_t)(h >> 16);
            tx[11] = (uint8_t)(h >> 8);
            tx[12] = (uint8_t)(h & 0xFFU);
            tx[13] = (uint8_t)FW_GIT_DIRTY;
            tx[14] = (uint8_t)'c';
            tx[15] = (uint8_t)'f';
            tx[16] = (uint8_t)'w';
            break;
        }

        case 0x11U: /* Host mode switch: 0 = Vial, 1 = VIA */
            if (rx[2] <= 1U) {
                nv_cfg->host_mode = rx[2];
                actions->req_save_nv = true;
                actions->has_host_mode_cmd = true;
                actions->host_mode = rx[2];
                tx[2] = 0x00U;
                tx[3] = rx[2];
            } else {
                tx[2] = 0xFFU;
            }
            break;

        case 0xB0U:
            actions->req_bootloader = true;
            tx[2] = 0x00U;
            break;

        default:
            tx[2] = 0xFFU;
            break;
    }
}

void vial_hid_process_packet(const uint8_t rx[32],
                             uint8_t tx[32],
                             mtkb60ble_nv_config_t *nv_cfg,
                             const power_save_ctx_t *pwr,
                             const vial_telemetry_view_t *view,
                             vial_actions_t *actions) {
    memset(actions, 0, sizeof(*actions));
    memcpy(tx, rx, 32U);

    uint8_t cmd = rx[0];
    if (cmd == 0xFEU) {
        handle_vial(rx, tx);
        return;
    }
    if (cmd == 0xFDU) {
        handle_vendor_0xfd(rx, tx, nv_cfg, pwr, view, actions);
        return;
    }

    bool via_mode = (nv_cfg->host_mode == 1U);
    switch (cmd) {
        case 0x01U: {
            uint16_t proto = via_mode ? VIA_PROTO_VERSION_VIA : VIA_PROTO_VERSION_VIAL;
            tx[1] = (uint8_t)(proto >> 8);
            tx[2] = (uint8_t)(proto & 0xFFU);
            break;
        }

        case 0x02U: {
            uint8_t val_id = rx[1];
            if (val_id == 0x01U) {
                tx[2] = (uint8_t)(view->uptime_ms >> 24);
                tx[3] = (uint8_t)(view->uptime_ms >> 16);
                tx[4] = (uint8_t)(view->uptime_ms >> 8);
                tx[5] = (uint8_t)(view->uptime_ms & 0xFFU);
            } else if (val_id == 0x02U) {
                tx[2] = 0U;
                tx[3] = 0U;
                tx[4] = (uint8_t)(nv_cfg->layout_options >> 8);
                tx[5] = (uint8_t)(nv_cfg->layout_options & 0xFFU);
            } else if (val_id == 0x03U && view->live_matrix != NULL) {
                if (via_mode) {
                    uint8_t off = rx[2];
                    tx[2] = off;
                    memset(&tx[3], 0, 29U);
                    for (uint8_t r = off; r < MATRIX_ROWS && (3U + (uint8_t)(r - off) * 2U + 1U) < 32U; r++) {
                        uint16_t m = view->live_matrix[r];
                        tx[3U + (uint8_t)(r - off) * 2U] = (uint8_t)(m >> 8);
                        tx[4U + (uint8_t)(r - off) * 2U] = (uint8_t)(m & 0xFFU);
                    }
                } else {
                    memset(&tx[2], 0, 30U);
                    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
                        uint16_t m = view->live_matrix[r];
                        tx[2U + r * 2U] = (uint8_t)(m >> 8);
                        tx[3U + r * 2U] = (uint8_t)(m & 0xFFU);
                    }
                }
            } else if (via_mode && val_id == 0x04U) { /* FIRMWARE_VERSION */
                uint32_t v = (uint32_t)FW_VERSION_U32;
                tx[2] = (uint8_t)(v >> 24);
                tx[3] = (uint8_t)(v >> 16);
                tx[4] = (uint8_t)(v >> 8);
                tx[5] = (uint8_t)(v & 0xFFU);
            } else if (via_mode && val_id == 0x06U) { /* KEYCODES_VERSION */
                uint32_t kv = (uint32_t)VIA_KEYCODES_VERSION;
                tx[2] = (uint8_t)(kv >> 24);
                tx[3] = (uint8_t)(kv >> 16);
                tx[4] = (uint8_t)(kv >> 8);
                tx[5] = (uint8_t)(kv & 0xFFU);
            } else {
                tx[0] = 0xFFU;
            }
            break;
        }

        case 0x03U:
            if (rx[1] == 0x02U) {
                nv_cfg->layout_options = ((uint16_t)rx[4] << 8) | (uint16_t)rx[5];
                actions->req_save_nv = true;
            } else if (via_mode && rx[1] == 0x05U) { /* DEVICE_INDICATION (identify) */
                actions->req_identify = true;
            } else {
                tx[0] = 0xFFU;
            }
            break;

        case 0x04U: {
            uint8_t layer = rx[1], row = rx[2], col = rx[3];
            if (layer < KEYMAP_LAYERS && row < MATRIX_ROWS && col < MATRIX_COLS) {
                uint16_t kc = nv_cfg->keymap[layer][row][col];
                tx[4] = (uint8_t)(kc >> 8);
                tx[5] = (uint8_t)(kc & 0xFFU);
            } else {
                tx[0] = 0xFFU;
            }
            break;
        }

        case 0x05U: {
            uint8_t layer = rx[1], row = rx[2], col = rx[3];
            uint16_t kc = ((uint16_t)rx[4] << 8) | (uint16_t)rx[5];
            if (layer < KEYMAP_LAYERS && row < MATRIX_ROWS && col < MATRIX_COLS) {
                nv_cfg->keymap[layer][row][col] = kc;
                actions->req_save_nv = true;
            } else {
                tx[0] = 0xFFU;
            }
            break;
        }

        case 0x06U:
            memcpy(nv_cfg->keymap, g_mtkb60ble_defaults.keymap, sizeof(nv_cfg->keymap));
            actions->req_save_nv = true;
            break;

        case 0x07U:
        case 0x08U:
        case 0x09U:
            break;

        case 0x0AU:
            actions->req_ee_reset = true;
            break;

        case 0x0BU:
            actions->req_bootloader = true;
            break;

        case 0x0CU:
        case 0x0DU:
        case 0x0FU:
        case 0x10U:
            memset(&tx[1], 0, 31U);
            break;

        case 0x0EU: /* MACRO_GET_BUFFER: preserve offset/size echo in tx[1..3] */
            memset(&tx[4], 0, 28U);
            break;

        case 0x11U:
            tx[1] = KEYMAP_LAYERS;
            break;

        case 0x12U: {
            uint16_t off = ((uint16_t)rx[1] << 8) | (uint16_t)rx[2];
            uint8_t sz = rx[3];
            if (sz > 28U) sz = 28U;
            for (uint8_t i = 0; i + 1U < sz && (uint32_t)(off + i + 1U) < KEYMAP_BYTE_SIZE; i += 2U) {
                uint16_t kc = keymap_get_by_byte_offset(nv_cfg, (uint16_t)(off + i));
                tx[4U + i] = (uint8_t)(kc >> 8);
                tx[5U + i] = (uint8_t)(kc & 0xFFU);
            }
            break;
        }

        case 0x13U: {
            uint16_t off = ((uint16_t)rx[1] << 8) | (uint16_t)rx[2];
            uint8_t sz = rx[3];
            if (sz > 28U) sz = 28U;
            for (uint8_t i = 0; i + 1U < sz && (uint32_t)(off + i + 1U) < KEYMAP_BYTE_SIZE; i += 2U) {
                uint16_t kc = ((uint16_t)rx[4U + i] << 8) | (uint16_t)rx[5U + i];
                keymap_set_by_byte_offset(nv_cfg, (uint16_t)(off + i), kc);
            }
            actions->req_save_nv_deferred = true;
            break;
        }

        default:
            tx[0] = 0xFFU;
            break;
    }
}
