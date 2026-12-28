#include "ble_hid.h"
#include "board_nrf51.h"
#include "bond_store.h"
#include "policy.h"
#include "power_off.h"
#include "radio_update.h"
#include "report_fifo.h"

#include "ble.h"
#include "ble_gap.h"
#include "ble_gatt.h"
#include "ble_gatts.h"
#include "ble_hci.h"
#include "ble_types.h"
#include "nrf.h"
#include "nrf_error.h"
#include "nrf_nvic.h"
#include "nrf_sdm.h"
#include "nrf_soc.h"

#if defined(ENABLE_RF24) && ENABLE_RF24
#include "nrf51_hal.h"
#include "rf24_core.h"
#endif

#include <string.h>

#define UUID_SVC_DIS 0x180AU
#define UUID_SVC_BAS 0x180FU
#define UUID_SVC_HIDS 0x1812U
#define UUID_CHAR_BATT_LEVEL 0x2A19U
#define UUID_CHAR_BOOT_KBD_IN 0x2A22U
#define UUID_CHAR_MFG_NAME 0x2A29U
#define UUID_CHAR_BOOT_KBD_OUT 0x2A32U
#define UUID_CHAR_HID_INFO 0x2A4AU
#define UUID_CHAR_REPORT_MAP 0x2A4BU
#define UUID_CHAR_HID_CTRL_PT 0x2A4CU
#define UUID_CHAR_HID_REPORT 0x2A4DU
#define UUID_CHAR_PROTOCOL_MODE 0x2A4EU
#define UUID_CHAR_PNP_ID 0x2A50U
#define UUID_DESC_REPORT_REF 0x2908U

#define CH_NAME_MAX (BLE_NAME_MAX + 2U)
#define ADV_HDR_LEN 13U

#define ADV_INTERVAL_FAST 0x0020U
#define ADV_TIMEOUT_FAST_S 30U
#define ADV_INTERVAL_SLOW 0x00F4U
#define ADV_TIMEOUT_SLOW_S 150U


typedef enum {
    ADV_ST_OFF = 0,
    ADV_ST_FAST,
    ADV_ST_SLOW
} adv_mode_t;

_Static_assert(BOARD_NAME_LEN <= BLE_NAME_MAX, "BOARD_NAME must fit the BLE name limit");
_Static_assert((ADV_HDR_LEN + CH_NAME_MAX) <= BLE_GAP_ADV_MAX_SIZE, "advertising data must fit one packet");

nrf_nvic_state_t nrf_nvic_state = {0};

static const uint8_t s_hid_report_map[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00,
    0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01, 0x95, 0x05,
    0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05,
    0x91, 0x02, 0x95, 0x01, 0x75, 0x03, 0x91, 0x01,
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x26, 0xFF,
    0x00, 0x05, 0x07, 0x19, 0x00, 0x2A, 0xFF, 0x00,
    0x81, 0x00, 0xC0,
    0x05, 0x01, 0x09, 0x80, 0xA1, 0x01, 0x85, 0x02,
    0x15, 0x00, 0x26, 0xB7, 0x00, 0x19, 0x00, 0x29,
    0xB7, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0,
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03,
    0x15, 0x00, 0x26, 0xFF, 0x03, 0x19, 0x00, 0x2A,
    0xFF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00,
    0xC0
};

static const uint8_t s_mfg_name[] = BOARD_MFG_NAME;
static const uint8_t s_pnp_id[7] = { 0x02U, 0x09U, 0x12U, 0x01U, 0x00U, 0x00U, 0x01U };
static const uint8_t s_hid_info[4] = { 0x11U, 0x01U, 0x00U, 0x03U };

static uint32_t s_ble_evt_buf[(sizeof(ble_evt_t) + 64U + 3U) / 4U];
static uint16_t s_conn_handle = BLE_CONN_HANDLE_INVALID;
static uint8_t s_adv_mode = (uint8_t)ADV_ST_OFF;
static bool s_pair_active = false;
static bool s_link_is_window = false;
static uint8_t s_pair_salt = 0U;
static uint32_t s_pair_deadline = 0UL;
static bool s_sd_enabled = false;
static bool s_sleeping = false;
static bool s_reconfigure_on_disconnect = false;
static bool s_link_encrypted = false;
static bool s_peer_bonded = false;
static bool s_link_ready_sent = false;
static bool s_conn_param_sent = false;
static bool s_idle_relaxed = false;
static bool s_link_drop = false;
static uint8_t s_link_ch = 0U;
static bool s_link_deadline_armed = false;
static uint32_t s_link_deadline = 0UL;
static bool s_adv_retry_armed = false;
static uint32_t s_adv_retry_at = 0UL;
static bool s_caps_on = false;
static uint8_t s_proto_mode = 1U;
static uint8_t s_batt_level = 100U;

static uint32_t s_led_last_tick = 0UL;
static bool s_led_on = false;

static report_hold_t s_hold;

static ble_gatts_char_handles_t s_h_batt;
static ble_gatts_char_handles_t s_h_proto_mode;
static ble_gatts_char_handles_t s_h_ctrl_pt;
static ble_gatts_char_handles_t s_h_boot_in;
static ble_gatts_char_handles_t s_h_boot_out;
static ble_gatts_char_handles_t s_h_kbd_in;
static ble_gatts_char_handles_t s_h_kbd_out;
static ble_gatts_char_handles_t s_h_sys_in;
static ble_gatts_char_handles_t s_h_cons_in;

static ble_gap_enc_key_t s_own_enc_key;
static ble_gap_id_key_t s_peer_id_key;

#if defined(ENABLE_RF24) && ENABLE_RF24
static bool s_rf24_active = false;
static nrf51_hal_ctx_t s_rf24_hal_ctx;
static rf24_hal_t s_rf24_hal;
static rf24_core_t s_rf24_core;
static rf24_runner_t s_rf24_runner;
#endif

static void sd_fault_handler(uint32_t id, uint32_t pc, uint32_t info) {
    (void)id;
    (void)pc;
    (void)info;
    NVIC_SystemReset();
}

static void check_sd_err(uint32_t err) {
    if (err != NRF_SUCCESS) {
        if (s_sd_enabled) {
            (void)sd_nvic_SystemReset();
        } else {
            NVIC_SystemReset();
        }
    }
}

static uint8_t format_channel_name(uint8_t ch, uint8_t out[CH_NAME_MAX]) {
    const uint8_t *custom = bond_store_get_name();
    uint8_t len = 0U;

    while (len < BLE_NAME_MAX && custom[len] != 0U) {
        len++;
    }
    if (len == 0U) {
        custom = (const uint8_t *)BOARD_NAME;
        len = (uint8_t)BOARD_NAME_LEN;
    }
    memcpy(out, custom, len);
    out[len] = (uint8_t)'-';
    out[len + 1U] = (uint8_t)('1' + ((ch < BOND_SLOTS) ? ch : 0U));
    return (uint8_t)(len + 2U);
}

static void apply_gap_name(uint8_t ch) {
    ble_gap_conn_sec_mode_t no_perm;
    uint8_t name[CH_NAME_MAX];
    uint8_t adv[ADV_HDR_LEN + CH_NAME_MAX];
    uint8_t len = format_channel_name(ch, name);

    BLE_GAP_CONN_SEC_MODE_SET_NO_ACCESS(&no_perm);
    (void)sd_ble_gap_device_name_set(&no_perm, name, len);

    adv[0] = 2U;
    adv[1] = BLE_GAP_AD_TYPE_FLAGS;
    adv[2] = BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE;
    adv[3] = 3U;
    adv[4] = BLE_GAP_AD_TYPE_16BIT_SERVICE_UUID_COMPLETE;
    adv[5] = (uint8_t)(UUID_SVC_HIDS & 0xFFU);
    adv[6] = (uint8_t)((UUID_SVC_HIDS >> 8U) & 0xFFU);
    adv[7] = 3U;
    adv[8] = BLE_GAP_AD_TYPE_APPEARANCE;
    adv[9] = (uint8_t)(BLE_APPEARANCE_HID_KEYBOARD & 0xFFU);
    adv[10] = (uint8_t)((BLE_APPEARANCE_HID_KEYBOARD >> 8U) & 0xFFU);
    adv[11] = (uint8_t)(len + 1U);
    adv[12] = BLE_GAP_AD_TYPE_COMPLETE_LOCAL_NAME;
    memcpy(&adv[ADV_HDR_LEN], name, len);
    (void)sd_ble_gap_adv_data_set(adv, (uint8_t)(ADV_HDR_LEN + len), 0, 0U);
}

static void apply_gap_identity(uint8_t ch) {
    ble_gap_addr_t addr;

    memset(&addr, 0, sizeof(addr));
    addr.addr_type = BLE_GAP_ADDR_TYPE_RANDOM_STATIC;
    bond_store_get_channel_addr_salted(ch, s_pair_active ? s_pair_salt : bond_store_get_salt(ch), addr.addr);
    (void)sd_ble_gap_address_set(BLE_GAP_ADDR_CYCLE_MODE_NONE, &addr);
    apply_gap_name(ch);
}

static void handle_name_cmd(const uart_cmd_t *cmd) {
    if (cmd->name_set) {
        bond_store_set_name(cmd->name);
        if (s_sd_enabled) {
            apply_gap_name(bond_store_get_active_ch());
        } else {
            bond_store_commit_offline();
        }
    }
    (void)uart_proto_send_ble_name(bond_store_get_name());
}

static void start_adv(bool fast) {
    ble_gap_adv_params_t params;
    uint32_t err;

    if (s_sleeping || s_conn_handle != BLE_CONN_HANDLE_INVALID) {
        return;
    }
    (void)sd_ble_gap_adv_stop();
    memset(&params, 0, sizeof(params));
    params.type = BLE_GAP_ADV_TYPE_ADV_IND;
    params.fp = BLE_GAP_ADV_FP_ANY;
    params.interval = fast ? ADV_INTERVAL_FAST : ADV_INTERVAL_SLOW;
    params.timeout = fast ? ADV_TIMEOUT_FAST_S : ADV_TIMEOUT_SLOW_S;
    err = sd_ble_gap_adv_start(&params);
    if (err == NRF_SUCCESS) {
        s_adv_retry_armed = false;
        s_adv_mode = fast ? (uint8_t)ADV_ST_FAST : (uint8_t)ADV_ST_SLOW;
        s_led_last_tick = power_off_ticks();
        s_led_on = true;
        power_off_set_led(true);
    } else {
        s_adv_mode = (uint8_t)ADV_ST_OFF;
        s_led_on = false;
        power_off_set_led(false);
        s_adv_retry_armed = true;
        s_adv_retry_at = (power_off_ticks() + POLICY_ADV_RETRY_TICKS) & POLICY_TICK_MASK;
        power_off_schedule_wake(POLICY_ADV_RETRY_TICKS);
    }
}

static void restart_adv_if_idle(void) {
    if (policy_adv_restart_needed(s_conn_handle != BLE_CONN_HANDLE_INVALID, s_sleeping,
                                  s_adv_mode == (uint8_t)ADV_ST_OFF)) {
        start_adv(true);
    }
}

static void add_char_simple(
    uint16_t svc_handle,
    uint16_t uuid16,
    uint8_t props,
    bool enc_read,
    bool enc_write,
    bool has_cccd,
    bool cccd_enc,
    uint8_t vloc,
    uint16_t init_len,
    uint16_t max_len,
    const uint8_t *init_val,
    ble_gatts_char_handles_t *handles
) {
    ble_uuid_t uuid;
    ble_gatts_char_md_t char_md;
    ble_gatts_attr_md_t attr_md;
    ble_gatts_attr_md_t cccd_md;
    ble_gatts_attr_t attr;

    memset(&char_md, 0, sizeof(char_md));
    memset(&attr_md, 0, sizeof(attr_md));
    memset(&cccd_md, 0, sizeof(cccd_md));
    memset(&attr, 0, sizeof(attr));

    char_md.char_props.read = (props & 0x01U) ? 1U : 0U;
    char_md.char_props.write_wo_resp = (props & 0x02U) ? 1U : 0U;
    char_md.char_props.write = (props & 0x04U) ? 1U : 0U;
    char_md.char_props.notify = (props & 0x08U) ? 1U : 0U;

    if (has_cccd) {
        BLE_GAP_CONN_SEC_MODE_SET_OPEN(&cccd_md.read_perm);
        if (cccd_enc) {
            BLE_GAP_CONN_SEC_MODE_SET_ENC_NO_MITM(&cccd_md.write_perm);
        } else {
            BLE_GAP_CONN_SEC_MODE_SET_OPEN(&cccd_md.write_perm);
        }
        cccd_md.vloc = BLE_GATTS_VLOC_STACK;
        char_md.p_cccd_md = &cccd_md;
    }

    if ((props & 0x09U) != 0U) {
        if (enc_read) {
            BLE_GAP_CONN_SEC_MODE_SET_ENC_NO_MITM(&attr_md.read_perm);
        } else {
            BLE_GAP_CONN_SEC_MODE_SET_OPEN(&attr_md.read_perm);
        }
    } else {
        BLE_GAP_CONN_SEC_MODE_SET_NO_ACCESS(&attr_md.read_perm);
    }

    if ((props & 0x06U) != 0U) {
        if (enc_write) {
            BLE_GAP_CONN_SEC_MODE_SET_ENC_NO_MITM(&attr_md.write_perm);
        } else {
            BLE_GAP_CONN_SEC_MODE_SET_OPEN(&attr_md.write_perm);
        }
    } else {
        BLE_GAP_CONN_SEC_MODE_SET_NO_ACCESS(&attr_md.write_perm);
    }

    attr_md.vloc = vloc;
    BLE_UUID_BLE_ASSIGN(uuid, uuid16);
    attr.p_uuid = &uuid;
    attr.p_attr_md = &attr_md;
    attr.init_len = init_len;
    attr.max_len = max_len;
    attr.p_value = (uint8_t *)(uintptr_t)init_val;

    check_sd_err(sd_ble_gatts_characteristic_add(svc_handle, &char_md, &attr, handles));
}

static void add_report_ref_desc(uint16_t char_val_handle, uint8_t report_id, uint8_t report_type) {
    ble_uuid_t uuid;
    ble_gatts_attr_md_t md;
    ble_gatts_attr_t attr;
    uint8_t ref[2];
    uint16_t desc_handle;

    ref[0] = report_id;
    ref[1] = report_type;
    memset(&md, 0, sizeof(md));
    BLE_GAP_CONN_SEC_MODE_SET_OPEN(&md.read_perm);
    BLE_GAP_CONN_SEC_MODE_SET_NO_ACCESS(&md.write_perm);
    md.vloc = BLE_GATTS_VLOC_STACK;

    BLE_UUID_BLE_ASSIGN(uuid, UUID_DESC_REPORT_REF);
    memset(&attr, 0, sizeof(attr));
    attr.p_uuid = &uuid;
    attr.p_attr_md = &md;
    attr.init_len = 2U;
    attr.max_len = 2U;
    attr.p_value = ref;

    check_sd_err(sd_ble_gatts_descriptor_add(char_val_handle, &attr, &desc_handle));
}

static void init_services(void) {
    ble_uuid_t uuid;
    uint16_t svc_handle = 0U;
    uint8_t zero8[8] = {0};
    uint8_t proto_init = 1U;
    uint8_t ctrl_init = 0U;
    ble_gatts_char_handles_t tmp_h;

    BLE_UUID_BLE_ASSIGN(uuid, UUID_SVC_DIS);
    check_sd_err(sd_ble_gatts_service_add(BLE_GATTS_SRVC_TYPE_PRIMARY, &uuid, &svc_handle));
    add_char_simple(
        svc_handle, UUID_CHAR_MFG_NAME, 0x01U, false, false, false, false,
        BLE_GATTS_VLOC_USER, (uint16_t)(sizeof(s_mfg_name) - 1U),
        (uint16_t)(sizeof(s_mfg_name) - 1U), s_mfg_name, &tmp_h
    );
    add_char_simple(
        svc_handle, UUID_CHAR_PNP_ID, 0x01U, false, false, false, false,
        BLE_GATTS_VLOC_USER, (uint16_t)sizeof(s_pnp_id), (uint16_t)sizeof(s_pnp_id), s_pnp_id, &tmp_h
    );

    BLE_UUID_BLE_ASSIGN(uuid, UUID_SVC_BAS);
    check_sd_err(sd_ble_gatts_service_add(BLE_GATTS_SRVC_TYPE_PRIMARY, &uuid, &svc_handle));
    add_char_simple(
        svc_handle, UUID_CHAR_BATT_LEVEL, 0x09U, false, false, true, false,
        BLE_GATTS_VLOC_STACK, 1U, 1U, &s_batt_level, &s_h_batt
    );

    BLE_UUID_BLE_ASSIGN(uuid, UUID_SVC_HIDS);
    check_sd_err(sd_ble_gatts_service_add(BLE_GATTS_SRVC_TYPE_PRIMARY, &uuid, &svc_handle));
    add_char_simple(
        svc_handle, UUID_CHAR_HID_INFO, 0x01U, false, false, false, false,
        BLE_GATTS_VLOC_USER, (uint16_t)sizeof(s_hid_info), (uint16_t)sizeof(s_hid_info), s_hid_info, &tmp_h
    );
    add_char_simple(
        svc_handle, UUID_CHAR_REPORT_MAP, 0x01U, false, false, false, false,
        BLE_GATTS_VLOC_USER, (uint16_t)sizeof(s_hid_report_map),
        (uint16_t)sizeof(s_hid_report_map), s_hid_report_map, &tmp_h
    );
    add_char_simple(
        svc_handle, UUID_CHAR_HID_CTRL_PT, 0x02U, false, true, false, false,
        BLE_GATTS_VLOC_STACK, 1U, 1U, &ctrl_init, &s_h_ctrl_pt
    );
    add_char_simple(
        svc_handle, UUID_CHAR_PROTOCOL_MODE, 0x03U, false, true, false, false,
        BLE_GATTS_VLOC_STACK, 1U, 1U, &proto_init, &s_h_proto_mode
    );
    add_char_simple(
        svc_handle, UUID_CHAR_BOOT_KBD_IN, 0x09U, true, false, true, true,
        BLE_GATTS_VLOC_STACK, 8U, 8U, zero8, &s_h_boot_in
    );
    add_char_simple(
        svc_handle, UUID_CHAR_BOOT_KBD_OUT, 0x07U, true, true, false, false,
        BLE_GATTS_VLOC_STACK, 1U, 1U, zero8, &s_h_boot_out
    );
    add_char_simple(
        svc_handle, UUID_CHAR_HID_REPORT, 0x09U, true, false, true, true,
        BLE_GATTS_VLOC_STACK, 8U, 8U, zero8, &s_h_kbd_in
    );
    add_report_ref_desc(s_h_kbd_in.value_handle, 1U, 1U);
    add_char_simple(
        svc_handle, UUID_CHAR_HID_REPORT, 0x07U, true, true, false, false,
        BLE_GATTS_VLOC_STACK, 1U, 1U, zero8, &s_h_kbd_out
    );
    add_report_ref_desc(s_h_kbd_out.value_handle, 1U, 2U);
    add_char_simple(
        svc_handle, UUID_CHAR_HID_REPORT, 0x09U, true, false, true, true,
        BLE_GATTS_VLOC_STACK, 2U, 2U, zero8, &s_h_sys_in
    );
    add_report_ref_desc(s_h_sys_in.value_handle, 2U, 1U);
    add_char_simple(
        svc_handle, UUID_CHAR_HID_REPORT, 0x09U, true, false, true, true,
        BLE_GATTS_VLOC_STACK, 2U, 2U, zero8, &s_h_cons_in
    );
    add_report_ref_desc(s_h_cons_in.value_handle, 3U, 1U);
}

static bool cccd_is_notify_enabled(uint16_t cccd_handle) {
    uint8_t buf[2] = {0};
    ble_gatts_value_t val;

    if (s_conn_handle == BLE_CONN_HANDLE_INVALID || cccd_handle == BLE_GATT_HANDLE_INVALID) {
        return false;
    }
    val.len = 2U;
    val.offset = 0U;
    val.p_value = buf;
    if (sd_ble_gatts_value_get(s_conn_handle, cccd_handle, &val) != NRF_SUCCESS) {
        return false;
    }
    return (buf[0] & 0x01U) != 0U;
}

static bool link_bond_active(void) {
    return s_conn_handle != BLE_CONN_HANDLE_INVALID && s_link_encrypted && s_peer_bonded && !s_link_drop;
}

static void save_active_sys_attr(void) {
    if (s_pair_active) {
        return;
    }
    const bond_slot_t *slot = bond_store_get_slot(s_link_ch);
    uint8_t buf[BOND_SYS_ATTR_MAX];
    uint16_t len = (uint16_t)sizeof(buf);

    if (!link_bond_active() || slot == 0 || slot->valid == 0U) {
        return;
    }
    if (sd_ble_gatts_sys_attr_get(s_conn_handle, buf, &len, 0UL) == NRF_SUCCESS && len > 0U) {
        bond_store_update_sys_attr(s_link_ch, buf, len);
    }
}

static void open_pair_window(void) {
    uint8_t ch = bond_store_get_active_ch();

    save_active_sys_attr();
    report_hold_clear(&s_hold);
    s_pair_salt = policy_pair_window_salt(bond_store_get_salt(ch));
    s_pair_deadline = (power_off_ticks() + POLICY_PAIR_WINDOW_TICKS) & POLICY_TICK_MASK;
    s_pair_active = true;
    power_off_schedule_wake(POLICY_PAIR_WINDOW_TICKS);
    s_link_ready_sent = false;
    s_link_encrypted = false;
    s_peer_bonded = false;
    if (s_conn_handle != BLE_CONN_HANDLE_INVALID) {
        s_link_drop = true;
        s_reconfigure_on_disconnect = true;
        (void)sd_ble_gap_disconnect(s_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
    } else {
        (void)sd_ble_gap_adv_stop();
        apply_gap_identity(ch);
        start_adv(true);
    }
}

static void end_pair_window(void) {
    s_pair_active = false;
    if (s_conn_handle != BLE_CONN_HANDLE_INVALID) {
        s_link_drop = true;
        s_reconfigure_on_disconnect = true;
        (void)sd_ble_gap_disconnect(s_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
    } else {
        (void)sd_ble_gap_adv_stop();
        apply_gap_identity(bond_store_get_active_ch());
        start_adv(true);
    }
}

static bool try_restore_sys_attr(void) {
    const bond_slot_t *slot = bond_store_get_slot(s_link_ch);

    if (!link_bond_active() || slot == 0 || slot->valid == 0U) {
        return false;
    }
    if (slot->sys_attr_len == 0U || slot->sys_attr_len > BOND_SYS_ATTR_MAX) {
        return false;
    }
    return sd_ble_gatts_sys_attr_set(s_conn_handle, slot->sys_attr, slot->sys_attr_len, 0UL) == NRF_SUCCESS;
}

static void maybe_emit_link_ready(void) {
    if (!link_bond_active() || s_link_ready_sent) {
        return;
    }
    if (cccd_is_notify_enabled(s_h_kbd_in.cccd_handle) || cccd_is_notify_enabled(s_h_boot_in.cccd_handle)) {
        s_link_ready_sent = true;
        (void)uart_proto_send_link_ready(s_link_ch);
        (void)uart_proto_send_caps(s_caps_on);
        if (!s_conn_param_sent) {
            s_conn_param_sent = true;
            (void)sd_ble_gap_conn_param_update(s_conn_handle, 0);
        }
    }
}

static bool send_hvx_report(uint16_t val_handle, const uint8_t *data, uint16_t len) {
    ble_gatts_hvx_params_t hvx;
    uint16_t hvx_len = len;
    uint32_t err;

    if (s_conn_handle == BLE_CONN_HANDLE_INVALID) {
        return true;
    }
    memset(&hvx, 0, sizeof(hvx));
    hvx.handle = val_handle;
    hvx.type = BLE_GATT_HVX_NOTIFICATION;
    hvx.offset = 0U;
    hvx.p_len = &hvx_len;
    hvx.p_data = (uint8_t *)(uintptr_t)data;
    err = sd_ble_gatts_hvx(s_conn_handle, &hvx);
    if (err == BLE_ERROR_NO_TX_PACKETS || err == NRF_ERROR_BUSY) {
        return false;
    }
    return true;
}

static bool send_held_report(void *ctx, uint8_t kind, const uint8_t *data, uint8_t len) {
    uint16_t h;

    (void)ctx;
    if (kind == REPORT_HOLD_KIND_CONS) {
        h = s_h_cons_in.value_handle;
    } else if (kind == REPORT_HOLD_KIND_SYS) {
        h = s_h_sys_in.value_handle;
    } else {
        h = (s_proto_mode == 0U) ? s_h_boot_in.value_handle : s_h_kbd_in.value_handle;
    }
    return send_hvx_report(h, data, len);
}

static bool report_link_ready(void) {
    return policy_report_send_ready(
        s_conn_handle != BLE_CONN_HANDLE_INVALID,
        s_link_encrypted,
        s_peer_bonded,
        cccd_is_notify_enabled(s_h_kbd_in.cccd_handle) || cccd_is_notify_enabled(s_h_boot_in.cccd_handle),
        s_link_drop
    );
}

static bool report_hold_allowed(void) {
    const bond_slot_t *slot = bond_store_get_slot(bond_store_get_active_ch());

    return policy_report_hold_allowed(slot != 0 && slot->valid != 0U, s_pair_active, s_sleeping);
}

static void flush_pending_reports(void) {
    if (!report_hold_pending(&s_hold)) {
        return;
    }
    report_hold_flush(&s_hold, power_off_ticks(), report_link_ready(), report_hold_allowed(), send_held_report, 0);
}

static void service_hold_expiry(void) {
    uint32_t now = power_off_ticks();
    uint32_t at = 0UL;

    if (!report_hold_pending(&s_hold) || report_link_ready()) {
        return;
    }
    if (report_hold_oldest(&s_hold, now, &at) && !policy_report_expired(now, at)) {
        power_off_schedule_wake(policy_ticks_until(now, (at + POLICY_REPORT_HOLD_TICKS) & POLICY_TICK_MASK));
    }
}

static void service_timers(void) {
    uint32_t now = power_off_ticks();
    bool connected = s_conn_handle != BLE_CONN_HANDLE_INVALID;

    if (s_pair_active) {
        if (policy_deadline_reached(now, s_pair_deadline)) {
            end_pair_window();
        } else {
            power_off_schedule_wake(policy_ticks_until(now, s_pair_deadline));
        }
    }
    if (s_adv_retry_armed) {
        if (!policy_adv_restart_needed(connected, s_sleeping, s_adv_mode == (uint8_t)ADV_ST_OFF)) {
            s_adv_retry_armed = false;
        } else if (policy_deadline_reached(now, s_adv_retry_at)) {
            s_adv_retry_armed = false;
            start_adv(true);
        } else {
            power_off_schedule_wake(policy_ticks_until(now, s_adv_retry_at));
        }
    }
    service_hold_expiry();
    if (s_link_deadline_armed) {
        if (!connected || s_link_encrypted) {
            s_link_deadline_armed = false;
        } else if (policy_deadline_reached(now, s_link_deadline)) {
            s_link_deadline_armed = false;
            (void)sd_ble_gap_disconnect(s_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
        } else {
            power_off_schedule_wake(policy_ticks_until(now, s_link_deadline));
        }
    }
}

static void handle_ble_evt(const ble_evt_t *evt) {
    switch (evt->header.evt_id) {
        case BLE_GAP_EVT_CONNECTED: {
            ble_gatts_value_t pmode_val;
            uint8_t pmode = 1U;
            const bond_slot_t *slot;

            s_conn_handle = evt->evt.gap_evt.conn_handle;
            s_adv_mode = (uint8_t)ADV_ST_OFF;
            s_adv_retry_armed = false;
            s_led_on = false;
            power_off_set_led(false);
            s_link_ch = bond_store_get_active_ch();
            s_link_drop = false;
            s_link_encrypted = false;
            s_peer_bonded = false;
            s_link_ready_sent = false;
            s_conn_param_sent = false;
            s_idle_relaxed = false;
            s_proto_mode = 1U;
            s_link_is_window = s_pair_active;
            slot = bond_store_get_slot(s_link_ch);
            s_link_deadline = (power_off_ticks() + policy_link_timeout_ticks(slot != 0 && slot->valid != 0U && !s_pair_active))
                              & POLICY_TICK_MASK;
            s_link_deadline_armed = true;
            pmode_val.len = 1U;
            pmode_val.offset = 0U;
            pmode_val.p_value = &pmode;
            (void)sd_ble_gatts_value_set(BLE_CONN_HANDLE_INVALID, s_h_proto_mode.value_handle, &pmode_val);
            break;
        }

        case BLE_GAP_EVT_DISCONNECTED:
            if (s_link_drop) {
                report_hold_clear(&s_hold);
            }
            save_active_sys_attr();
            s_link_is_window = false;
            s_conn_handle = BLE_CONN_HANDLE_INVALID;
            s_link_encrypted = false;
            s_peer_bonded = false;
            s_link_drop = false;
            s_link_deadline_armed = false;
            s_link_ready_sent = false;
            s_conn_param_sent = false;
            s_idle_relaxed = false;
            if (!s_sleeping) {
                if (s_reconfigure_on_disconnect) {
                    s_reconfigure_on_disconnect = false;
                    apply_gap_identity(bond_store_get_active_ch());
                }
                start_adv(true);
            }
            break;

        case BLE_GAP_EVT_TIMEOUT:
            if (evt->evt.gap_evt.params.timeout.src == BLE_GAP_TIMEOUT_SRC_ADVERTISING) {
                if (s_adv_mode == (uint8_t)ADV_ST_FAST) {
                    start_adv(false);
                } else {
                    s_adv_mode = (uint8_t)ADV_ST_OFF;
                    s_led_on = false;
                    power_off_set_led(false);
                }
            }
            break;

        case BLE_GAP_EVT_SEC_PARAMS_REQUEST: {
            ble_gap_sec_params_t sec_params;
            ble_gap_sec_keyset_t keyset;
            const bond_slot_t *slot = bond_store_get_slot(s_link_ch);
            uint32_t err;

            if (s_link_drop) {
                break;
            }
            if (!policy_pairing_window_allowed(s_pair_active, slot != 0 && slot->valid != 0U, s_link_encrypted && s_peer_bonded)) {
                (void)sd_ble_gap_sec_params_reply(s_conn_handle, BLE_GAP_SEC_STATUS_PAIRING_NOT_SUPP, 0, 0);
                break;
            }

            memset(&sec_params, 0, sizeof(sec_params));
            sec_params.bond = 1U;
            sec_params.mitm = 0U;
            sec_params.lesc = 0U;
            sec_params.keypress = 0U;
            sec_params.io_caps = BLE_GAP_IO_CAPS_NONE;
            sec_params.oob = 0U;
            sec_params.min_key_size = 7U;
            sec_params.max_key_size = 16U;
            sec_params.kdist_own.enc = 1U;
            sec_params.kdist_peer.id = evt->evt.gap_evt.params.sec_params_request.peer_params.kdist_peer.id;

            memset(&s_own_enc_key, 0, sizeof(s_own_enc_key));
            memset(&s_peer_id_key, 0, sizeof(s_peer_id_key));
            memset(&keyset, 0, sizeof(keyset));
            keyset.keys_own.p_enc_key = &s_own_enc_key;
            keyset.keys_peer.p_id_key = &s_peer_id_key;

            err = sd_ble_gap_sec_params_reply(
                s_conn_handle, BLE_GAP_SEC_STATUS_SUCCESS, &sec_params, &keyset
            );
            if (err != NRF_SUCCESS) {
                (void)sd_ble_gap_disconnect(s_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
            }
            break;
        }

        case BLE_GAP_EVT_SEC_INFO_REQUEST: {
            const ble_gap_evt_sec_info_request_t *req = &evt->evt.gap_evt.params.sec_info_request;
            const bond_slot_t *slot = bond_store_get_slot(s_link_ch);
            ble_gap_enc_info_t enc;

            if (s_link_drop) {
                break;
            }
            if (!s_pair_active && slot != 0 && slot->valid != 0U && req->enc_info != 0U &&
                req->master_id.ediv == slot->ediv &&
                memcmp(req->master_id.rand, slot->rand, 8U) == 0) {
                s_peer_bonded = true;
                memset(&enc, 0, sizeof(enc));
                memcpy(enc.ltk, slot->ltk, 16U);
                enc.lesc = (slot->enc_flags & 0x01U) ? 1U : 0U;
                enc.auth = (slot->enc_flags & 0x02U) ? 1U : 0U;
                enc.ltk_len = slot->key_size;
                (void)sd_ble_gap_sec_info_reply(s_conn_handle, &enc, 0, 0);
            } else {
                s_peer_bonded = false;
                (void)sd_ble_gap_sec_info_reply(s_conn_handle, 0, 0, 0);
            }
            break;
        }

        case BLE_GAP_EVT_AUTH_STATUS: {
            const ble_gap_evt_auth_status_t *auth = &evt->evt.gap_evt.params.auth_status;

            if (s_link_drop) {
                break;
            }
            if (auth->auth_status == BLE_GAP_SEC_STATUS_SUCCESS && auth->bonded != 0U) {
                bond_slot_t slot;

                if (s_link_is_window && !s_pair_active) {
                    break;
                }
                memset(&slot, 0, sizeof(slot));
                slot.valid = 1U;
                slot.addr_type = s_peer_id_key.id_addr_info.addr_type;
                memcpy(slot.peer_addr, s_peer_id_key.id_addr_info.addr, 6U);
                memcpy(slot.ltk, s_own_enc_key.enc_info.ltk, 16U);
                slot.ediv = s_own_enc_key.master_id.ediv;
                memcpy(slot.rand, s_own_enc_key.master_id.rand, 8U);
                slot.key_size = s_own_enc_key.enc_info.ltk_len;
                slot.enc_flags = (uint8_t)((s_own_enc_key.enc_info.lesc & 1U) |
                                           ((s_own_enc_key.enc_info.auth & 1U) << 1U));
                memcpy(slot.peer_irk, s_peer_id_key.id_info.irk, 16U);
                slot.reserved[0] = s_link_is_window ? s_pair_salt : bond_store_get_salt(s_link_ch);
                bond_store_set_slot(s_link_ch, &slot);
                if (s_link_is_window) {
                    s_pair_active = false;
                    s_link_is_window = false;
                    s_reconfigure_on_disconnect = true;
                }
                s_peer_bonded = true;
                save_active_sys_attr();
                maybe_emit_link_ready();
            }
            break;
        }

        case BLE_GAP_EVT_CONN_SEC_UPDATE: {
            const ble_gap_conn_sec_t *cs = &evt->evt.gap_evt.params.conn_sec_update.conn_sec;

            if (s_link_drop) {
                break;
            }
            s_link_encrypted = (cs->sec_mode.sm == 1U) && (cs->sec_mode.lv >= 2U);
            if (s_link_encrypted) {
                (void)try_restore_sys_attr();
            }
            maybe_emit_link_ready();
            break;
        }

        case BLE_GAP_EVT_CONN_PARAM_UPDATE_REQUEST:
            (void)sd_ble_gap_conn_param_update(
                s_conn_handle, &evt->evt.gap_evt.params.conn_param_update_request.conn_params
            );
            break;

        case BLE_GATTS_EVT_SYS_ATTR_MISSING:
            if (!try_restore_sys_attr() && s_conn_handle != BLE_CONN_HANDLE_INVALID) {
                (void)sd_ble_gatts_sys_attr_set(s_conn_handle, 0, 0U, 0UL);
            }
            maybe_emit_link_ready();
            break;

        case BLE_GATTS_EVT_WRITE: {
            const ble_gatts_evt_write_t *w = &evt->evt.gatts_evt.params.write;
            if (w->handle == s_h_kbd_out.value_handle || w->handle == s_h_boot_out.value_handle) {
                if (w->len >= 1U) {
                    s_caps_on = (w->data[0] & 0x02U) != 0U;
                    (void)uart_proto_send_caps(s_caps_on);
                }
            } else if (w->handle == s_h_proto_mode.value_handle) {
                if (w->len >= 1U) {
                    s_proto_mode = (w->data[0] == 0U) ? 0U : 1U;
                }
            } else if (w->handle == s_h_kbd_in.cccd_handle || w->handle == s_h_boot_in.cccd_handle) {
                save_active_sys_attr();
                maybe_emit_link_ready();
            } else if (w->handle == s_h_sys_in.cccd_handle || w->handle == s_h_cons_in.cccd_handle ||
                       w->handle == s_h_batt.cccd_handle) {
                save_active_sys_attr();
            }
            break;
        }

        case BLE_EVT_TX_COMPLETE:
            flush_pending_reports();
            break;

        default:
            break;
    }
}

#if defined(ENABLE_RF24) && ENABLE_RF24
static bool s_force_ble_boot = false;

static bool init_rf24_session(bool allow_auto_pair);
#endif

void ble_hid_init(void) {
    nrf_clock_lf_cfg_t lf_cfg;
    ble_enable_params_t ble_cfg;
    ble_gap_conn_params_t ppcp;
    uint32_t app_ram_base = APP_RAM_BASE_ADDR;
    uint8_t ch;
#if defined(ENABLE_RF24) && ENABLE_RF24
    bool rf24_fallback = false;
    bool force_ble = s_force_ble_boot;
    uint8_t raw_gpreg = (uint8_t)(NRF_POWER->GPREGRET & 0xFFUL);
    bool nv_rf24 = (!force_ble) && (!rf24_boot_mode_decode(raw_gpreg)) && nrf51_hal_nv_boot_rf24();

    s_force_ble_boot = false;
    if (rf24_boot_should_enter(force_ble, raw_gpreg, nv_rf24)) {
        s_sd_enabled = false;
        s_sleeping = false;
        nrf51_hal_start_lfclk_rc();
        NRF_RTC1->TASKS_STOP = 1UL;
        NRF_RTC1->TASKS_CLEAR = 1UL;
        NRF_RTC1->PRESCALER = 31UL;
        NRF_RTC1->INTENCLR = 0xFFFFFFFFUL;
        NRF_RTC1->EVTENCLR = 0xFFFFFFFFUL;
        NRF_RTC1->EVENTS_COMPARE[0] = 0UL;
        NRF_RTC1->TASKS_START = 1UL;
        if (init_rf24_session(false)) {
            s_rf24_hal_ctx.rtc_last = 0UL;
            return;
        }
        s_rf24_hal_ctx.rtc_last = 0UL;
        NRF_POWER->GPREGRET = (uint32_t)rf24_boot_mode_encode(false);
        rf24_fallback = true;
    }
#endif

    memset(&lf_cfg, 0, sizeof(lf_cfg));
    lf_cfg.source = NRF_CLOCK_LF_SRC_RC;
    lf_cfg.rc_ctiv = 16U;
    lf_cfg.rc_temp_ctiv = 2U;
    lf_cfg.xtal_accuracy = NRF_CLOCK_LF_XTAL_ACCURACY_250_PPM;
    check_sd_err(sd_softdevice_enable(&lf_cfg, sd_fault_handler));
    s_sd_enabled = true;

    check_sd_err(sd_power_dcdc_mode_set(NRF_POWER_DCDC_DISABLE));
    check_sd_err(sd_power_mode_set(NRF_POWER_MODE_LOWPWR));

    check_sd_err(sd_nvic_SetPriority(SWI2_IRQn, APP_IRQ_PRIORITY_LOW));
    check_sd_err(sd_nvic_ClearPendingIRQ(SWI2_IRQn));
    check_sd_err(sd_nvic_EnableIRQ(SWI2_IRQn));

    memset(&ble_cfg, 0, sizeof(ble_cfg));
    ble_cfg.common_enable_params.vs_uuid_count = 0U;
    ble_cfg.gap_enable_params.periph_conn_count = 1U;
    ble_cfg.gap_enable_params.central_conn_count = 0U;
    ble_cfg.gap_enable_params.central_sec_count = 0U;
    ble_cfg.gatts_enable_params.service_changed = 0U;
    ble_cfg.gatts_enable_params.attr_tab_size = BLE_GATTS_ATTR_TAB_SIZE_DEFAULT;
    check_sd_err(sd_ble_enable(&ble_cfg, &app_ram_base));
    if (app_ram_base > APP_RAM_BASE_ADDR) {
        (void)sd_nvic_SystemReset();
    }

    check_sd_err(sd_ble_gap_tx_power_set(0));
    check_sd_err(sd_ble_gap_appearance_set(BLE_APPEARANCE_HID_KEYBOARD));

    memset(&ppcp, 0, sizeof(ppcp));
    ppcp.min_conn_interval = POLICY_PPCP_MIN_CONN_INT;
    ppcp.max_conn_interval = POLICY_PPCP_MAX_CONN_INT;
    ppcp.slave_latency = POLICY_PPCP_SLAVE_LATENCY;
    ppcp.conn_sup_timeout = POLICY_PPCP_CONN_SUP_TIMEOUT;
    check_sd_err(sd_ble_gap_ppcp_set(&ppcp));

    ch = bond_store_get_active_ch();
    apply_gap_identity(ch);
    init_services();
    start_adv(true);
#if defined(ENABLE_RF24) && ENABLE_RF24
    if (rf24_fallback) {
        (void)uart_proto_send_mode(ch);
    }
#endif
}

#if defined(ENABLE_RF24) && ENABLE_RF24
static void rf24_radio_off(void) {
    NRF_RADIO->SHORTS = 0UL;
    if ((NRF_RADIO->STATE & 0x0FUL) != 0UL) {
        uint32_t spin = 100000UL;
        NRF_RADIO->EVENTS_DISABLED = 0UL;
        NRF_RADIO->TASKS_DISABLE = 1UL;
        while (NRF_RADIO->EVENTS_DISABLED == 0UL && spin > 0UL) {
            spin--;
        }
    }
    NRF_RADIO->POWER = 0UL;
    NRF_TIMER2->TASKS_STOP = 1UL;
    NRF_TIMER2->TASKS_SHUTDOWN = 1UL;
    NRF_CLOCK->TASKS_HFCLKSTOP = 1UL;
}

static void restore_app_irq_priorities(void) {
    static const IRQn_Type sd_irqs[] = {
        POWER_CLOCK_IRQn, RADIO_IRQn, TIMER0_IRQn, TIMER1_IRQn, TIMER2_IRQn,
        RTC0_IRQn, TEMP_IRQn, RNG_IRQn, ECB_IRQn, CCM_AAR_IRQn,
        SWI2_IRQn, SWI4_IRQn, SWI5_IRQn
    };
    size_t i;

    for (i = 0U; i < (sizeof(sd_irqs) / sizeof(sd_irqs[0])); i++) {
        NVIC_DisableIRQ(sd_irqs[i]);
        NVIC_ClearPendingIRQ(sd_irqs[i]);
    }
    NVIC_SetPriority(UART0_IRQn, APP_IRQ_PRIORITY_UART);
    NVIC_SetPriority(GPIOTE_IRQn, APP_IRQ_PRIORITY_LOW);
    NVIC_SetPriority(RTC1_IRQn, APP_IRQ_PRIORITY_LOW);
    NVIC_SetPriority(SWI2_IRQn, APP_IRQ_PRIORITY_LOW);
}

#if !RF24_RECEIVER_OLD
static void build_rf24_pair_cfg(unifying_pair_cfg_t *cfg) {
    const uint8_t wpid[2] = { 0x40U, 0x2DU };
    uint8_t serial[4];

    serial[0] = (uint8_t)(NRF_FICR->DEVICEID[0] & 0xFFUL);
    serial[1] = (uint8_t)((NRF_FICR->DEVICEID[0] >> 8U) & 0xFFUL);
    serial[2] = (uint8_t)((NRF_FICR->DEVICEID[0] >> 16U) & 0xFFUL);
    serial[3] = (uint8_t)((NRF_FICR->DEVICEID[0] >> 24U) & 0xFFUL);
    rf24_init_kbd_pair_cfg(cfg,
                           wpid,
                           serial,
                           (const uint8_t *)BOARD_NAME,
                           BOARD_NAME_LEN,
                           s_batt_level,
                           (RF24_UNIFYING_PROTOCOL_CONFIRMED != 0));
}
#endif

static rf24_err_t core_init_for_build(void) {
#if RF24_RECEIVER_OLD
    return rf24_core_init(&s_rf24_core, &s_rf24_hal, NULL);
#else
    unifying_pair_cfg_t cfg;

    build_rf24_pair_cfg(&cfg);
    return rf24_core_init(&s_rf24_core, &s_rf24_hal, &cfg);
#endif
}

static bool init_rf24_session(bool allow_auto_pair) {
    uint32_t now_ms;
    rf24_err_t err;

    nrf51_hal_bind(&s_rf24_hal, &s_rf24_hal_ctx);
    s_rf24_hal_ctx.clock_ready = true;
    s_rf24_hal_ctx.rtc_last = power_off_ticks();
    err = core_init_for_build();
    if (err != RF24_OK || !s_rf24_core.backend_ready) {
        s_rf24_active = false;
        return false;
    }
    (void)rf24_core_set_saved_mode(&s_rf24_core, true);
    NRF_POWER->GPREGRET = (uint32_t)rf24_boot_mode_encode(true);
    s_rf24_active = true;
    now_ms = s_rf24_hal.now_ms(s_rf24_hal.ctx);
    rf24_runner_init(&s_rf24_runner, &s_rf24_core, now_ms);
    (void)uart_proto_send_mode(UART_MODE_RF24);
    (void)uart_proto_send_caps(false);
    (void)rf24_runner_on_enter(&s_rf24_runner, now_ms, allow_auto_pair);
    return true;
}

static void enter_rf24_mode(void) {
    if (!s_rf24_active) {
        if (s_sd_enabled) {
            uint32_t start_tick = power_off_ticks();

            report_hold_clear(&s_hold);
            s_pair_active = false;
            s_adv_mode = (uint8_t)ADV_ST_OFF;
            s_led_on = false;
            power_off_set_led(false);
            (void)sd_ble_gap_adv_stop();

            if (s_conn_handle != BLE_CONN_HANDLE_INVALID) {
                save_active_sys_attr();
                (void)sd_ble_gap_disconnect(s_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
                while (s_conn_handle != BLE_CONN_HANDLE_INVALID) {
                    ble_hid_poll_events();
                    bond_store_poll();
                    if (((power_off_ticks() - start_tick) & 0x00FFFFFFUL) >= 150UL) {
                        break;
                    }
                }
            }

            start_tick = power_off_ticks();
            while (bond_store_is_busy()) {
                ble_hid_poll_events();
                bond_store_poll();
                if (((power_off_ticks() - start_tick) & 0x00FFFFFFUL) >= 250UL) {
                    break;
                }
            }

            s_conn_handle = BLE_CONN_HANDLE_INVALID;
            s_link_encrypted = false;
            s_peer_bonded = false;
            s_link_ready_sent = false;
            s_conn_param_sent = false;
            s_idle_relaxed = false;
            s_link_drop = false;
            s_reconfigure_on_disconnect = false;

            (void)sd_nvic_DisableIRQ(SWI2_IRQn);
            check_sd_err(sd_softdevice_disable());
            s_sd_enabled = false;

            restore_app_irq_priorities();
            NVIC_EnableIRQ(UART0_IRQn);
            NVIC_EnableIRQ(GPIOTE_IRQn);
            NVIC_EnableIRQ(RTC1_IRQn);
        }

        if (!init_rf24_session(true)) {
            s_rf24_active = false;
            s_sleeping = false;
            s_force_ble_boot = true;
            NRF_POWER->GPREGRET = (uint32_t)rf24_boot_mode_encode(false);
            NRF_CLOCK->TASKS_CTSTOP = 1UL;
            NRF_CLOCK->INTENCLR = 0xFFFFFFFFUL;
            restore_app_irq_priorities();
            ble_hid_init();
            (void)uart_proto_send_mode(bond_store_get_active_ch());
        }
        return;
    }
    if (rf24_core_is_pairing(&s_rf24_core)) {
        (void)rf24_core_cancel_pairing(&s_rf24_core);
    }
    (void)uart_proto_send_mode(UART_MODE_RF24);
}

static void exit_rf24_to_ble(uint8_t ch) {
    rf24_runner_on_exit(&s_rf24_runner);
    rf24_radio_off();
    (void)rf24_core_set_saved_mode(&s_rf24_core, false);
    NRF_POWER->GPREGRET = (uint32_t)rf24_boot_mode_encode(false);
    s_rf24_active = false;
    s_sleeping = false;
    s_force_ble_boot = true;
    NRF_CLOCK->TASKS_CTSTOP = 1UL;
    NRF_CLOCK->INTENCLR = 0xFFFFFFFFUL;
    restore_app_irq_priorities();
    ble_hid_init();
    if (ch < BOND_SLOTS && ch != bond_store_get_active_ch()) {
        bond_store_set_active_ch(ch);
        (void)sd_ble_gap_adv_stop();
        apply_gap_identity(ch);
        start_adv(true);
    }
    (void)uart_proto_send_mode((ch < BOND_SLOTS) ? ch : bond_store_get_active_ch());
    (void)uart_proto_send_caps(false);
}

static void rf24_poll_forward_caps(uint32_t now_ms) {
    bool caps_on;

    (void)rf24_runner_poll(&s_rf24_runner, now_ms);
    if (rf24_runner_take_caps(&s_rf24_runner, &caps_on)) {
        (void)uart_proto_send_caps(caps_on);
    }
}

static void handle_rf24_cmd(const uart_cmd_t *cmd) {
    uint32_t now_ms = s_rf24_hal.now_ms(s_rf24_hal.ctx);

    switch (cmd->type) {
        case UART_MSG_KEYBOARD: {
            rf24_kbd_report_t rep;

            rep.mods = cmd->mods;
            rep.reserved = 0U;
            memcpy(rep.keys, cmd->keys, 6U);
            (void)rf24_runner_enqueue_keyboard(&s_rf24_runner, &rep, now_ms);
            rf24_poll_forward_caps(now_ms);
            break;
        }
        case UART_MSG_CONSUMER:
            (void)rf24_runner_enqueue_media(&s_rf24_runner, cmd->usage16, now_ms);
            rf24_poll_forward_caps(now_ms);
            break;
        case UART_MSG_BATTERY:
            s_batt_level = (cmd->battery_pct > 100U) ? 100U : cmd->battery_pct;
            rf24_core_set_battery_pct(&s_rf24_core, s_batt_level);
            break;
        case UART_MSG_PAIR:
            if (rf24_runner_prepare_pair(&s_rf24_runner) == RF24_OK) {
                (void)rf24_core_start_pairing(&s_rf24_core);
            }
            if (rf24_core_is_pairing(&s_rf24_core)) {
                power_off_schedule_wake(10UL);
            }
            break;
        case UART_MSG_UNPAIR:
            (void)rf24_runner_unpair(&s_rf24_runner);
            break;
        case UART_MSG_QUERY_MODE:
            (void)uart_proto_send_mode(UART_MODE_RF24);
            (void)uart_proto_send_caps(s_rf24_runner.caps_sent && s_rf24_runner.caps_last);
            break;
        case UART_MSG_RF_24G:
            enter_rf24_mode();
            break;
        case UART_MSG_SET_CH:
            if (cmd->channel < BOND_SLOTS) {
                exit_rf24_to_ble(cmd->channel);
            }
            break;
        case UART_MSG_BLE_NAME:
            handle_name_cmd(cmd);
            break;
        case UART_MSG_RADIO_UPDATE:
            radio_update_handle(cmd->radio_op);
            break;
        default:
            break;
    }
}
#endif

void ble_hid_poll_events(void) {
    uint32_t sys_evt;
    uint16_t len;
    uint32_t err;

#if defined(ENABLE_RF24) && ENABLE_RF24
    if (s_rf24_active) {
        rf24_poll_forward_caps(s_rf24_hal.now_ms(s_rf24_hal.ctx));
        return;
    }
#endif

    for (;;) {
        len = (uint16_t)sizeof(s_ble_evt_buf);
        err = sd_ble_evt_get((uint8_t *)s_ble_evt_buf, &len);
        if (err == NRF_ERROR_NOT_FOUND) {
            break;
        }
        if (err == NRF_SUCCESS) {
            handle_ble_evt((const ble_evt_t *)s_ble_evt_buf);
        } else {
            break;
        }
    }
    while (sd_evt_get(&sys_evt) == NRF_SUCCESS) {
        bond_store_on_sys_evt(sys_evt);
    }
    flush_pending_reports();
    service_timers();
}

static void apply_idle_conn_params(bool relaxed) {
    ble_gap_conn_params_t params;
    uint32_t err;

    if (s_idle_relaxed == relaxed) {
        return;
    }
    if (s_conn_handle == BLE_CONN_HANDLE_INVALID || s_sleeping || s_link_drop) {
        s_idle_relaxed = relaxed;
        return;
    }
    if (relaxed) {
        params.min_conn_interval = POLICY_PPCP_RELAXED_MIN_CONN_INT;
        params.max_conn_interval = POLICY_PPCP_RELAXED_MAX_CONN_INT;
        params.slave_latency = POLICY_PPCP_RELAXED_SLAVE_LATENCY;
        params.conn_sup_timeout = POLICY_PPCP_RELAXED_CONN_SUP_TIMEOUT;
        err = sd_ble_gap_conn_param_update(s_conn_handle, &params);
    } else {
        err = sd_ble_gap_conn_param_update(s_conn_handle, 0);
    }
    if (err == NRF_SUCCESS) {
        s_idle_relaxed = relaxed;
    }
}

void ble_hid_handle_cmd(const uart_cmd_t *cmd) {
    if (cmd == 0) {
        return;
    }
#if defined(ENABLE_RF24) && ENABLE_RF24
    if (s_rf24_active) {
        handle_rf24_cmd(cmd);
        return;
    }
#endif
    switch (cmd->type) {
        case UART_MSG_KEYBOARD: {
            uint8_t rep[REPORT_FIFO_REPORT_LEN];

            if (s_link_drop) {
                break;
            }
            restart_adv_if_idle();
            rep[0] = cmd->mods;
            rep[1] = 0x00U;
            memcpy(&rep[2], cmd->keys, 6U);
            (void)report_fifo_push(&s_hold.kbd, rep, power_off_ticks());
            flush_pending_reports();
            if (s_idle_relaxed) {
                apply_idle_conn_params(false);
            }
            break;
        }

        case UART_MSG_CONSUMER:
            if (s_link_drop) {
                break;
            }
            restart_adv_if_idle();
            {
                uint8_t b[REPORT_HOLD_CONS_LEN] = { (uint8_t)(cmd->usage16 & 0xFFU), (uint8_t)((cmd->usage16 >> 8U) & 0xFFU) };

                report_hold_set_slot(&s_hold.cons, b, power_off_ticks());
            }
            flush_pending_reports();
            if (s_idle_relaxed) {
                apply_idle_conn_params(false);
            }
            break;

        case UART_MSG_SYSTEM:
            if (s_link_drop) {
                break;
            }
            restart_adv_if_idle();
            {
                uint8_t b[REPORT_HOLD_CONS_LEN] = { (uint8_t)(cmd->usage16 & 0xFFU), (uint8_t)((cmd->usage16 >> 8U) & 0xFFU) };

                report_hold_set_slot(&s_hold.sys, b, power_off_ticks());
            }
            flush_pending_reports();
            if (s_idle_relaxed) {
                apply_idle_conn_params(false);
            }
            break;

        case UART_MSG_BATTERY: {
            ble_gatts_value_t val;
            s_batt_level = (cmd->battery_pct > 100U) ? 100U : cmd->battery_pct;
            val.len = 1U;
            val.offset = 0U;
            val.p_value = &s_batt_level;
            (void)sd_ble_gatts_value_set(BLE_CONN_HANDLE_INVALID, s_h_batt.value_handle, &val);
            if (s_conn_handle != BLE_CONN_HANDLE_INVALID && cccd_is_notify_enabled(s_h_batt.cccd_handle)) {
                (void)send_hvx_report(s_h_batt.value_handle, &s_batt_level, 1U);
            }
            break;
        }

        case UART_MSG_UNPAIR:
            bond_store_clear_slot(bond_store_get_active_ch());
            report_hold_clear(&s_hold);
            if (s_pair_active) {
                end_pair_window();
            }
            s_link_ready_sent = false;
            s_link_encrypted = false;
            s_peer_bonded = false;
            if (s_conn_handle != BLE_CONN_HANDLE_INVALID) {
                s_link_drop = true;
                s_reconfigure_on_disconnect = true;
                (void)sd_ble_gap_disconnect(s_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
            } else {
                start_adv(true);
            }
            break;

        case UART_MSG_SET_CH:
            if (s_pair_active) {
                end_pair_window();
            }
            if (cmd->channel < BOND_SLOTS) {
                uint8_t cur = bond_store_get_active_ch();
                if (cmd->channel != cur) {
                    report_hold_clear(&s_hold);
                    bond_store_set_active_ch(cmd->channel);
                    s_link_ready_sent = false;
                    s_link_encrypted = false;
                    s_peer_bonded = false;
                    if (s_conn_handle != BLE_CONN_HANDLE_INVALID) {
                        s_link_drop = true;
                        s_reconfigure_on_disconnect = true;
                        (void)sd_ble_gap_disconnect(s_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
                    } else {
                        (void)sd_ble_gap_adv_stop();
                        apply_gap_identity(cmd->channel);
                        start_adv(true);
                    }
                } else if (s_conn_handle == BLE_CONN_HANDLE_INVALID && s_adv_mode == (uint8_t)ADV_ST_OFF) {
                    start_adv(true);
                }
                (void)uart_proto_send_mode(cmd->channel);
            }
            break;

        case UART_MSG_PAIR:
            open_pair_window();
            break;

        case UART_MSG_BLE_NAME:
            handle_name_cmd(cmd);
            break;
        case UART_MSG_RADIO_UPDATE:
            radio_update_handle(cmd->radio_op);
            break;

        case UART_MSG_IDLE_MODE:
            apply_idle_conn_params(cmd->idle_relaxed);
            break;

        case UART_MSG_QUERY_MODE:
            (void)uart_proto_send_mode(bond_store_get_active_ch());
            if (s_link_ready_sent) {
                (void)uart_proto_send_caps(s_caps_on);
            }
            break;

#if defined(ENABLE_RF24) && ENABLE_RF24
        case UART_MSG_RF_24G:
            enter_rf24_mode();
            break;
#endif

        default:
            break;
    }
}

uint32_t ble_hid_tick_led(void) {
    uint32_t now;
    uint32_t period;
    uint32_t elapsed;

#if defined(ENABLE_RF24) && ENABLE_RF24
    if (s_rf24_active) {
        uint32_t runner_wait_ms = 0UL;
        uint32_t led_wait_ms = 0UL;
        uint32_t wait_ms = 0UL;
        uint32_t now_ms = s_rf24_hal.now_ms(s_rf24_hal.ctx);
        bool led_on = false;
        bool has_led;
        bool has_runner;

        if (s_sleeping) {
            if (s_led_on) {
                s_led_on = false;
                power_off_set_led(false);
            }
            return 0UL;
        }
        has_led = rf24_runner_led_step(&s_rf24_runner, now_ms, &led_on, &led_wait_ms);
        if (led_on != s_led_on) {
            s_led_on = led_on;
            power_off_set_led(s_led_on);
        }
        has_runner = rf24_runner_next_wake_ms(&s_rf24_runner, now_ms, &runner_wait_ms);
        if (has_led && (!has_runner || led_wait_ms < runner_wait_ms)) {
            wait_ms = led_wait_ms;
        } else if (has_runner) {
            wait_ms = runner_wait_ms;
        }
        if (wait_ms > 0UL) {
            uint32_t ticks = ((wait_ms * POLICY_TICK_HZ) + 999UL) / 1000UL;
            return (ticks < POLICY_WAKE_MIN_TICKS) ? POLICY_WAKE_MIN_TICKS : ticks;
        }
        return 0UL;
    }
#endif

    if (s_adv_mode == (uint8_t)ADV_ST_OFF || s_conn_handle != BLE_CONN_HANDLE_INVALID) {
        if (s_led_on) {
            s_led_on = false;
            power_off_set_led(false);
        }
        return 0UL;
    }
    now = power_off_ticks();
    if (s_adv_mode == (uint8_t)ADV_ST_FAST) {
        period = s_led_on ? 100UL : 400UL;
    } else {
        period = s_led_on ? 50UL : 950UL;
    }
    elapsed = (now - s_led_last_tick) & 0x00FFFFFFUL;
    if (elapsed >= period) {
        s_led_on = !s_led_on;
        s_led_last_tick = now;
        power_off_set_led(s_led_on);
        if (s_adv_mode == (uint8_t)ADV_ST_FAST) {
            return s_led_on ? 100UL : 400UL;
        }
        return s_led_on ? 50UL : 950UL;
    }
    return period - elapsed;
}

void ble_hid_prepare_sleep(void) {
    uint32_t start_tick = power_off_ticks();

#if defined(ENABLE_RF24) && ENABLE_RF24
    if (s_rf24_active) {
        rf24_runner_on_sleep(&s_rf24_runner);
        rf24_radio_off();
        s_sleeping = true;
        s_led_on = false;
        power_off_set_led(false);
        return;
    }
#endif

    report_hold_clear(&s_hold);
    s_pair_active = false;
    s_sleeping = true;
    s_adv_mode = (uint8_t)ADV_ST_OFF;
    s_led_on = false;
    power_off_set_led(false);
    (void)sd_ble_gap_adv_stop();

    if (s_conn_handle != BLE_CONN_HANDLE_INVALID) {
        save_active_sys_attr();
        (void)sd_ble_gap_disconnect(s_conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
        while (s_conn_handle != BLE_CONN_HANDLE_INVALID) {
            ble_hid_poll_events();
            bond_store_poll();
            if (((power_off_ticks() - start_tick) & 0x00FFFFFFUL) >= 150UL) {
                break;
            }
        }
    }

    start_tick = power_off_ticks();
    while (bond_store_is_busy()) {
        ble_hid_poll_events();
        bond_store_poll();
        if (((power_off_ticks() - start_tick) & 0x00FFFFFFUL) >= 250UL) {
            break;
        }
    }
}

void ble_hid_resume_from_abort(void) {
    s_sleeping = false;
#if defined(ENABLE_RF24) && ENABLE_RF24
    if (s_rf24_active) {
        uint32_t now_ms;

        s_rf24_hal_ctx.clock_ready = true;
        s_rf24_hal_ctx.rtc_last = power_off_ticks();
        (void)core_init_for_build();
        now_ms = s_rf24_hal.now_ms(s_rf24_hal.ctx);
        (void)rf24_runner_on_wake(&s_rf24_runner, now_ms);
        return;
    }
#endif
    apply_gap_identity(bond_store_get_active_ch());
    start_adv(true);
}

bool ble_hid_is_connected(void) {
    return s_conn_handle != BLE_CONN_HANDLE_INVALID;
}

bool ble_hid_is_sd_enabled(void) {
    return s_sd_enabled;
}

bool ble_hid_is_rf24_active(void) {
#if defined(ENABLE_RF24) && ENABLE_RF24
    return s_rf24_active;
#else
    return false;
#endif
}

void SWI2_IRQHandler(void) {
}
