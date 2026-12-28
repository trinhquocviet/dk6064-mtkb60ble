#include "sd_mock.h"
#include "power_off.h"
#include <string.h>

stub_power_t stub_power;
stub_clock_t stub_clock;
stub_radio_t stub_radio;
stub_timer_t stub_timer2;
stub_rtc_t stub_rtc1;
stub_ficr_t stub_ficr;
sd_mock_state_t g_sd_mock;

static ble_evt_t s_ble_evts[32];
static uint8_t s_ble_evt_head = 0U;
static uint8_t s_ble_evt_tail = 0U;
static uint32_t s_sys_evts[32];
static uint8_t s_sys_evt_head = 0U;
static uint8_t s_sys_evt_tail = 0U;
static uint16_t s_next_handle = 1U;
static uint8_t s_peer_ltk[16];
static uint16_t s_peer_ediv;
static uint8_t s_peer_rand[8];
static uint8_t s_peer_addr[6];
static uint8_t s_peer_irk[16];

void sd_mock_reset(void) {
    memset(&stub_power, 0, sizeof(stub_power));
    memset(&stub_clock, 0, sizeof(stub_clock));
    memset(&stub_radio, 0, sizeof(stub_radio));
    memset(&stub_timer2, 0, sizeof(stub_timer2));
    memset(&stub_rtc1, 0, sizeof(stub_rtc1));
    memset(&stub_ficr, 0, sizeof(stub_ficr));
    stub_ficr.DEVICEID[0] = 0x12345678UL;
    memset(&g_sd_mock, 0, sizeof(g_sd_mock));
    s_ble_evt_head = 0U;
    s_ble_evt_tail = 0U;
    s_sys_evt_head = 0U;
    s_sys_evt_tail = 0U;
    s_next_handle = 1U;
    memset(s_peer_ltk, 0, sizeof(s_peer_ltk));
    s_peer_ediv = 0U;
    memset(s_peer_rand, 0, sizeof(s_peer_rand));
    memset(s_peer_addr, 0, sizeof(s_peer_addr));
    memset(s_peer_irk, 0, sizeof(s_peer_irk));
}

void sd_mock_push_ble_evt(const ble_evt_t *evt) {
    uint8_t next = (uint8_t)((s_ble_evt_head + 1U) % 32U);
    if (next != s_ble_evt_tail && evt != 0) {
        s_ble_evts[s_ble_evt_head] = *evt;
        s_ble_evt_head = next;
    }
}

void sd_mock_push_sys_evt(uint32_t sys_evt) {
    uint8_t next = (uint8_t)((s_sys_evt_head + 1U) % 32U);
    if (next != s_sys_evt_tail) {
        s_sys_evts[s_sys_evt_head] = sys_evt;
        s_sys_evt_head = next;
    }
}

void sd_mock_set_cccd(uint16_t cccd_handle, uint16_t val) {
    if (cccd_handle < 64U) {
        g_sd_mock.cccd[cccd_handle][0] = (uint8_t)(val & 0xFFU);
        g_sd_mock.cccd[cccd_handle][1] = (uint8_t)((val >> 8U) & 0xFFU);
    }
}

void sd_mock_populate_peer_keys(
    const uint8_t ltk[16],
    uint16_t ediv,
    const uint8_t rand8[8],
    const uint8_t peer_addr[6],
    const uint8_t irk[16]
) {
    memcpy(s_peer_ltk, ltk, 16U);
    s_peer_ediv = ediv;
    memcpy(s_peer_rand, rand8, 8U);
    memcpy(s_peer_addr, peer_addr, 6U);
    memcpy(s_peer_irk, irk, 16U);
}

void NVIC_DisableIRQ(IRQn_Type irq) {
    if ((uint32_t)irq < 32U) {
        g_sd_mock.nvic_enabled_mask &= ~(1UL << (uint32_t)irq);
        g_sd_mock.nvic_disable_calls[(uint32_t)irq]++;
    }
}

void NVIC_ClearPendingIRQ(IRQn_Type irq) {
    (void)irq;
}

void NVIC_SetPriority(IRQn_Type irq, uint32_t priority) {
    (void)irq;
    (void)priority;
}

void NVIC_EnableIRQ(IRQn_Type irq) {
    if ((uint32_t)irq < 32U) {
        g_sd_mock.nvic_enabled_mask |= (1UL << (uint32_t)irq);
        g_sd_mock.nvic_enable_calls[(uint32_t)irq]++;
    }
}

void NVIC_SystemReset(void) {
    g_sd_mock.nvic_reset_calls++;
}

uint32_t sd_nvic_SetPriority(IRQn_Type irq, uint32_t priority) {
    (void)irq;
    (void)priority;
    return NRF_SUCCESS;
}

uint32_t sd_nvic_ClearPendingIRQ(IRQn_Type irq) {
    (void)irq;
    return NRF_SUCCESS;
}

uint32_t sd_nvic_EnableIRQ(IRQn_Type irq) {
    if ((uint32_t)irq < 32U) {
        g_sd_mock.nvic_enabled_mask |= (1UL << (uint32_t)irq);
        g_sd_mock.nvic_enable_calls[(uint32_t)irq]++;
    }
    return NRF_SUCCESS;
}

uint32_t sd_nvic_DisableIRQ(IRQn_Type irq) {
    if ((uint32_t)irq < 32U) {
        g_sd_mock.nvic_enabled_mask &= ~(1UL << (uint32_t)irq);
        g_sd_mock.nvic_disable_calls[(uint32_t)irq]++;
    }
    return NRF_SUCCESS;
}

uint32_t sd_nvic_SystemReset(void) {
    g_sd_mock.sd_reset_calls++;
    return NRF_SUCCESS;
}

uint32_t sd_nvic_critical_region_enter(uint8_t *p_is_nested_critical_region) {
    if (p_is_nested_critical_region != 0) {
        *p_is_nested_critical_region = 0U;
    }
    return NRF_SUCCESS;
}

uint32_t sd_nvic_critical_region_exit(uint8_t is_nested_critical_region) {
    (void)is_nested_critical_region;
    return NRF_SUCCESS;
}

uint32_t sd_softdevice_enable(const nrf_clock_lf_cfg_t *p_clock_lf_cfg, nrf_fault_handler_t fault_handler) {
    (void)p_clock_lf_cfg;
    (void)fault_handler;
    if (g_sd_mock.sd_enable_err != NRF_SUCCESS) {
        return g_sd_mock.sd_enable_err;
    }
    g_sd_mock.sd_enabled = true;
    return NRF_SUCCESS;
}

uint32_t sd_softdevice_disable(void) {
    g_sd_mock.sd_enabled = false;
    g_sd_mock.sd_disable_calls++;
    return NRF_SUCCESS;
}

uint32_t sd_power_dcdc_mode_set(uint32_t dcdc_mode) {
    g_sd_mock.dcdc_mode_set_calls++;
    g_sd_mock.last_dcdc_mode = dcdc_mode;
    return NRF_SUCCESS;
}

uint32_t sd_power_mode_set(uint32_t power_mode) {
    g_sd_mock.power_mode_set_calls++;
    g_sd_mock.last_power_mode = power_mode;
    return NRF_SUCCESS;
}

uint32_t sd_power_system_off(void) {
    return NRF_SUCCESS;
}

uint32_t sd_evt_get(uint32_t *p_evt_id) {
    if (s_sys_evt_head == s_sys_evt_tail) {
        return NRF_ERROR_NOT_FOUND;
    }
    if (p_evt_id != 0) {
        *p_evt_id = s_sys_evts[s_sys_evt_tail];
    }
    s_sys_evt_tail = (uint8_t)((s_sys_evt_tail + 1U) % 32U);
    return NRF_SUCCESS;
}

uint32_t sd_power_gpregret_set(uint32_t gpregret_msk) {
    stub_power.GPREGRET |= gpregret_msk;
    return NRF_SUCCESS;
}

uint32_t sd_power_gpregret_clr(uint32_t gpregret_msk) {
    stub_power.GPREGRET &= ~gpregret_msk;
    return NRF_SUCCESS;
}

uint32_t sd_app_evt_wait(void) {
    return NRF_SUCCESS;
}

uint32_t sd_ble_enable(const ble_enable_params_t *p_ble_enable_params, uint32_t *p_app_ram_base) {
    if (p_ble_enable_params != 0) {
        g_sd_mock.ble_enable_params = *p_ble_enable_params;
    }
    (void)p_app_ram_base;
    return NRF_SUCCESS;
}

uint32_t sd_ble_evt_get(uint8_t *p_dest, uint16_t *p_len) {
    const ble_evt_t *ev;
    if (s_ble_evt_head == s_ble_evt_tail) {
        return NRF_ERROR_NOT_FOUND;
    }
    ev = &s_ble_evts[s_ble_evt_tail];
    if (ev->header.evt_id == BLE_GAP_EVT_CONNECTED ||
        (ev->header.evt_id == BLE_GAP_EVT_TIMEOUT &&
         ev->evt.gap_evt.params.timeout.src == BLE_GAP_TIMEOUT_SRC_ADVERTISING)) {
        g_sd_mock.adv_running = false;
    }
    if (p_dest != 0 && p_len != 0 && *p_len >= sizeof(ble_evt_t)) {
        memcpy(p_dest, ev, sizeof(ble_evt_t));
        *p_len = (uint16_t)sizeof(ble_evt_t);
    }
    s_ble_evt_tail = (uint8_t)((s_ble_evt_tail + 1U) % 32U);
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_address_set(uint8_t addr_cycle_mode, const ble_gap_addr_t *p_addr) {
    (void)addr_cycle_mode;
    g_sd_mock.addr_set_calls++;
    if (p_addr != 0) {
        g_sd_mock.gap_addr = *p_addr;
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_device_name_set(const ble_gap_conn_sec_mode_t *p_write_perm, const uint8_t *p_dev_name, uint16_t len) {
    uint16_t cpy = (len > 32U) ? 32U : len;
    (void)p_write_perm;
    g_sd_mock.dev_name_set_calls++;
    if (p_dev_name != 0 && cpy > 0U) {
        memcpy(g_sd_mock.dev_name, p_dev_name, cpy);
    }
    g_sd_mock.dev_name_len = len;
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_adv_data_set(const uint8_t *p_data, uint8_t dlen, const uint8_t *p_sr_data, uint8_t srdlen) {
    uint8_t cpy = (dlen > 31U) ? 31U : dlen;
    (void)p_sr_data;
    (void)srdlen;
    g_sd_mock.adv_data_set_calls++;
    memset(g_sd_mock.adv_data, 0, sizeof(g_sd_mock.adv_data));
    if (p_data != 0 && cpy > 0U) {
        memcpy(g_sd_mock.adv_data, p_data, cpy);
    }
    g_sd_mock.adv_data_len = dlen;
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_adv_start(const ble_gap_adv_params_t *p_adv_params) {
    g_sd_mock.adv_start_calls++;
    if (g_sd_mock.adv_start_err != NRF_SUCCESS) {
        return g_sd_mock.adv_start_err;
    }
    g_sd_mock.adv_running = true;
    g_sd_mock.adv_fast = (p_adv_params != 0 && p_adv_params->interval == 0x0020U);
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_adv_stop(void) {
    g_sd_mock.adv_stop_calls++;
    g_sd_mock.adv_running = false;
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_disconnect(uint16_t conn_handle, uint8_t hci_status_code) {
    ble_evt_t ev;

    (void)hci_status_code;
    g_sd_mock.disconnect_calls++;
    if (!g_sd_mock.defer_disconnect_evt) {
        memset(&ev, 0, sizeof(ev));
        ev.header.evt_id = BLE_GAP_EVT_DISCONNECTED;
        ev.evt.gap_evt.conn_handle = conn_handle;
        sd_mock_push_ble_evt(&ev);
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_tx_power_set(int8_t tx_power) {
    (void)tx_power;
    return g_sd_mock.tx_power_err;
}

uint32_t sd_ble_gap_appearance_set(uint16_t appearance) {
    (void)appearance;
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_ppcp_set(const ble_gap_conn_params_t *p_conn_params) {
    g_sd_mock.ppcp_set_calls++;
    if (p_conn_params != 0) {
        g_sd_mock.ppcp = *p_conn_params;
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_conn_param_update(uint16_t conn_handle, const ble_gap_conn_params_t *p_conn_params) {
    (void)conn_handle;
    (void)p_conn_params;
    g_sd_mock.conn_param_update_calls++;
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_sec_params_reply(
    uint16_t conn_handle,
    uint8_t sec_status,
    const ble_gap_sec_params_t *p_sec_params,
    const ble_gap_sec_keyset_t *p_sec_keyset
) {
    (void)conn_handle;
    g_sd_mock.sec_params_reply_calls++;
    g_sd_mock.last_sec_status = sec_status;
    if (p_sec_params != 0) {
        g_sd_mock.last_sec_params = *p_sec_params;
    }
    if (p_sec_keyset != 0) {
        g_sd_mock.last_keyset = *p_sec_keyset;
        if (p_sec_keyset->keys_own.p_enc_key != 0) {
            memcpy(p_sec_keyset->keys_own.p_enc_key->enc_info.ltk, s_peer_ltk, 16U);
            p_sec_keyset->keys_own.p_enc_key->enc_info.ltk_len = 16U;
            p_sec_keyset->keys_own.p_enc_key->master_id.ediv = s_peer_ediv;
            memcpy(p_sec_keyset->keys_own.p_enc_key->master_id.rand, s_peer_rand, 8U);
        }
        if (p_sec_keyset->keys_peer.p_id_key != 0) {
            p_sec_keyset->keys_peer.p_id_key->id_addr_info.addr_type = 0U;
            memcpy(p_sec_keyset->keys_peer.p_id_key->id_addr_info.addr, s_peer_addr, 6U);
            memcpy(p_sec_keyset->keys_peer.p_id_key->id_info.irk, s_peer_irk, 16U);
        }
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gap_sec_info_reply(
    uint16_t conn_handle,
    const ble_gap_enc_info_t *p_enc_info,
    const void *p_id_info,
    const void *p_sign_info
) {
    (void)conn_handle;
    (void)p_id_info;
    (void)p_sign_info;
    g_sd_mock.sec_info_reply_calls++;
    g_sd_mock.sec_info_reply_had_enc = (p_enc_info != 0);
    if (p_enc_info != 0) {
        g_sd_mock.last_sec_info_enc = *p_enc_info;
    } else {
        memset(&g_sd_mock.last_sec_info_enc, 0, sizeof(g_sd_mock.last_sec_info_enc));
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gatts_service_add(uint8_t type, const ble_uuid_t *p_uuid, uint16_t *p_handle) {
    uint16_t h = s_next_handle++;
    (void)type;
    if (p_handle != 0) {
        *p_handle = h;
    }
    if (g_sd_mock.svc_cnt < 8U) {
        g_sd_mock.svc_uuids[g_sd_mock.svc_cnt] = (p_uuid != 0) ? p_uuid->uuid : 0U;
        g_sd_mock.svc_handles[g_sd_mock.svc_cnt] = h;
        g_sd_mock.svc_cnt++;
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gatts_characteristic_add(
    uint16_t service_handle,
    const ble_gatts_char_md_t *p_char_md,
    const ble_gatts_attr_t *p_attr_char_value,
    ble_gatts_char_handles_t *p_handles
) {
    uint16_t vh = s_next_handle++;
    uint16_t ch = (p_char_md != 0 && p_char_md->p_cccd_md != 0) ? s_next_handle++ : BLE_GATT_HANDLE_INVALID;
    uint16_t uuid = (p_attr_char_value != 0 && p_attr_char_value->p_uuid != 0) ? p_attr_char_value->p_uuid->uuid : 0U;

    (void)service_handle;
    if (p_handles != 0) {
        p_handles->value_handle = vh;
        p_handles->user_desc_handle = BLE_GATT_HANDLE_INVALID;
        p_handles->cccd_handle = ch;
        p_handles->sccd_handle = BLE_GATT_HANDLE_INVALID;
    }
    if (g_sd_mock.char_cnt < 16U) {
        sd_mock_char_record_t *rec = &g_sd_mock.chars[g_sd_mock.char_cnt++];
        memset(rec, 0, sizeof(*rec));
        rec->svc_handle = service_handle;
        rec->uuid = uuid;
        rec->val_handle = vh;
        rec->cccd_handle = ch;
        if (p_attr_char_value != 0) {
            rec->max_len = p_attr_char_value->max_len;
            if (p_attr_char_value->p_attr_md != 0) {
                rec->read_sm = p_attr_char_value->p_attr_md->read_perm.sm;
                rec->read_lv = p_attr_char_value->p_attr_md->read_perm.lv;
                rec->write_sm = p_attr_char_value->p_attr_md->write_perm.sm;
                rec->write_lv = p_attr_char_value->p_attr_md->write_perm.lv;
            }
        }
        if (p_char_md != 0) {
            rec->props_read = p_char_md->char_props.read;
            rec->props_write_wo_resp = p_char_md->char_props.write_wo_resp;
            rec->props_write = p_char_md->char_props.write;
            rec->props_notify = p_char_md->char_props.notify;
            if (p_char_md->p_cccd_md != 0) {
                rec->has_cccd = true;
                rec->cccd_read_sm = p_char_md->p_cccd_md->read_perm.sm;
                rec->cccd_read_lv = p_char_md->p_cccd_md->read_perm.lv;
                rec->cccd_write_sm = p_char_md->p_cccd_md->write_perm.sm;
                rec->cccd_write_lv = p_char_md->p_cccd_md->write_perm.lv;
            }
        }
    }
    if (uuid == 0x2A19U) {
        g_sd_mock.h_batt_val = vh;
        g_sd_mock.h_batt_cccd = ch;
    } else if (uuid == 0x2A4EU) {
        g_sd_mock.h_proto_mode_val = vh;
    } else if (uuid == 0x2A22U) {
        g_sd_mock.h_boot_in_val = vh;
        g_sd_mock.h_boot_in_cccd = ch;
    } else if (uuid == 0x2A32U) {
        g_sd_mock.h_boot_out_val = vh;
    } else if (uuid == 0x2A4BU && p_attr_char_value->p_value != 0) {
        uint16_t rlen = (p_attr_char_value->init_len > 128U) ? 128U : p_attr_char_value->init_len;
        memcpy(g_sd_mock.report_map, p_attr_char_value->p_value, rlen);
        g_sd_mock.report_map_len = rlen;
    } else if (uuid == 0x2A4DU) {
        if (p_char_md != 0 && p_char_md->char_props.notify != 0U) {
            if (p_attr_char_value->max_len == 8U) {
                g_sd_mock.h_kbd_in_val = vh;
                g_sd_mock.h_kbd_in_cccd = ch;
            } else if (g_sd_mock.h_sys_in_val == 0U) {
                g_sd_mock.h_sys_in_val = vh;
                g_sd_mock.h_sys_in_cccd = ch;
            } else {
                g_sd_mock.h_cons_in_val = vh;
                g_sd_mock.h_cons_in_cccd = ch;
            }
        } else {
            g_sd_mock.h_kbd_out_val = vh;
        }
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gatts_descriptor_add(uint16_t char_handle, const ble_gatts_attr_t *p_attr, uint16_t *p_handle) {
    if (g_sd_mock.desc_cnt < 8U && p_attr != 0) {
        sd_mock_desc_record_t *d = &g_sd_mock.descs[g_sd_mock.desc_cnt++];
        uint16_t cpy = (p_attr->init_len > 4U) ? 4U : p_attr->init_len;
        memset(d, 0, sizeof(*d));
        d->char_handle = char_handle;
        d->uuid = (p_attr->p_uuid != 0) ? p_attr->p_uuid->uuid : 0U;
        d->len = p_attr->init_len;
        if (p_attr->p_value != 0 && cpy > 0U) {
            memcpy(d->data, p_attr->p_value, cpy);
        }
    }
    if (p_handle != 0) {
        *p_handle = s_next_handle++;
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gatts_value_get(uint16_t conn_handle, uint16_t handle, ble_gatts_value_t *p_value) {
    (void)conn_handle;
    if (p_value == 0 || p_value->p_value == 0 || handle >= 64U) {
        return NRF_ERROR_INVALID_STATE;
    }
    if (p_value->len >= 2U) {
        p_value->p_value[0] = g_sd_mock.cccd[handle][0];
        p_value->p_value[1] = g_sd_mock.cccd[handle][1];
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gatts_value_set(uint16_t conn_handle, uint16_t handle, ble_gatts_value_t *p_value) {
    (void)conn_handle;
    (void)handle;
    (void)p_value;
    return NRF_SUCCESS;
}

uint32_t sd_ble_gatts_hvx(uint16_t conn_handle, const ble_gatts_hvx_params_t *p_hvx_params) {
    (void)conn_handle;
    g_sd_mock.hvx_calls++;
    if (g_sd_mock.hvx_err != NRF_SUCCESS) {
        return g_sd_mock.hvx_err;
    }
    if (p_hvx_params != 0 && g_sd_mock.hvx_log_cnt < 32U) {
        sd_mock_hvx_record_t *rec = &g_sd_mock.hvx_log[g_sd_mock.hvx_log_cnt++];
        uint16_t len = (p_hvx_params->p_len != 0) ? *p_hvx_params->p_len : 0U;
        uint16_t cpy = (len > 16U) ? 16U : len;
        rec->handle = p_hvx_params->handle;
        rec->len = len;
        memset(rec->data, 0, sizeof(rec->data));
        if (p_hvx_params->p_data != 0 && cpy > 0U) {
            memcpy(rec->data, p_hvx_params->p_data, cpy);
        }
    }
    return NRF_SUCCESS;
}

uint32_t sd_ble_gatts_sys_attr_get(uint16_t conn_handle, uint8_t *p_sys_attr_data, uint16_t *p_len, uint32_t flags) {
    (void)conn_handle;
    (void)flags;
    g_sd_mock.sys_attr_get_calls++;
    if (p_sys_attr_data == 0 || p_len == 0) {
        return NRF_ERROR_INVALID_STATE;
    }
    if (g_sd_mock.stored_sys_attr_len == 0U) {
        *p_len = 0U;
        return NRF_ERROR_NOT_FOUND;
    }
    if (*p_len < g_sd_mock.stored_sys_attr_len) {
        return NRF_ERROR_NO_MEM;
    }
    memcpy(p_sys_attr_data, g_sd_mock.stored_sys_attr, g_sd_mock.stored_sys_attr_len);
    *p_len = g_sd_mock.stored_sys_attr_len;
    return NRF_SUCCESS;
}

uint32_t sd_ble_gatts_sys_attr_set(uint16_t conn_handle, const uint8_t *p_sys_attr_data, uint16_t len, uint32_t flags) {
    (void)conn_handle;
    (void)flags;
    g_sd_mock.sys_attr_set_calls++;
    if (p_sys_attr_data == 0) {
        g_sd_mock.stored_sys_attr_len = 0U;
    } else if (len <= 64U) {
        memcpy(g_sd_mock.stored_sys_attr, p_sys_attr_data, len);
        g_sd_mock.stored_sys_attr_len = len;
    }
    return NRF_SUCCESS;
}

#if defined(ENABLE_RF24) && ENABLE_RF24
rf24_mock_env_t g_rf24_mock;

void rf24_mock_reset(void) {
    memset(&g_rf24_mock, 0, sizeof(g_rf24_mock));
}

static rf24_err_t mock_rf24_set_channel(void *ctx, uint8_t ch) {
    (void)ctx;
    (void)ch;
    return RF24_OK;
}

static rf24_err_t mock_rf24_set_tx_addr(void *ctx, const uint8_t addr[RF24_ADDR_LEN]) {
    (void)ctx;
    (void)addr;
    return RF24_OK;
}

static rf24_err_t mock_rf24_set_cfg(void *ctx, const rf24_radio_cfg_t *cfg) {
    (void)ctx;
    (void)cfg;
    return RF24_OK;
}

static rf24_err_t mock_rf24_tx(
    void *ctx,
    const uint8_t *tx,
    uint8_t tx_len,
    uint8_t pid,
    uint8_t max_tries,
    uint8_t *ack_rx,
    uint8_t ack_max,
    uint8_t *ack_len
) {
    (void)ctx;
    (void)pid;
    (void)max_tries;
    g_rf24_mock.tx_calls++;
    if (tx != 0 && tx_len <= 32U) {
        memcpy(g_rf24_mock.last_tx, tx, tx_len);
        g_rf24_mock.last_tx_len = tx_len;
    }
    if (g_rf24_mock.next_tx_err != RF24_OK) {
        return g_rf24_mock.next_tx_err;
    }
    if (ack_len != 0) {
        uint8_t cpy = (g_rf24_mock.ack_len <= ack_max) ? g_rf24_mock.ack_len : ack_max;
        if (cpy > 0U && ack_rx != 0) {
            memcpy(ack_rx, g_rf24_mock.ack_payload, cpy);
        }
        *ack_len = cpy;
    }
    return RF24_OK;
}

static void mock_rf24_tx_idle(void *ctx) {
    (void)ctx;
}

#if !RF24_RECEIVER_OLD
static const uint8_t s_aes_sbox[256] = {
    0x63U, 0x7cU, 0x77U, 0x7bU, 0xf2U, 0x6bU, 0x6fU, 0xc5U,
    0x30U, 0x01U, 0x67U, 0x2bU, 0xfeU, 0xd7U, 0xabU, 0x76U,
    0xcaU, 0x82U, 0xc9U, 0x7dU, 0xfaU, 0x59U, 0x47U, 0xf0U,
    0xadU, 0xd4U, 0xa2U, 0xafU, 0x9cU, 0xa4U, 0x72U, 0xc0U,
    0xb7U, 0xfdU, 0x93U, 0x26U, 0x36U, 0x3fU, 0xf7U, 0xccU,
    0x34U, 0xa5U, 0xe5U, 0xf1U, 0x71U, 0xd8U, 0x31U, 0x15U,
    0x04U, 0xc7U, 0x23U, 0xc3U, 0x18U, 0x96U, 0x05U, 0x9aU,
    0x07U, 0x12U, 0x80U, 0xe2U, 0xebU, 0x27U, 0xb2U, 0x75U,
    0x09U, 0x83U, 0x2cU, 0x1aU, 0x1bU, 0x6eU, 0x5aU, 0xa0U,
    0x52U, 0x3bU, 0xd6U, 0xb3U, 0x29U, 0xe3U, 0x2fU, 0x84U,
    0x53U, 0xd1U, 0x00U, 0xedU, 0x20U, 0xfcU, 0xb1U, 0x5bU,
    0x6aU, 0xcbU, 0xbeU, 0x39U, 0x4aU, 0x4cU, 0x58U, 0xcfU,
    0xd0U, 0xefU, 0xaaU, 0xfbU, 0x43U, 0x4dU, 0x33U, 0x85U,
    0x45U, 0xf9U, 0x02U, 0x7fU, 0x50U, 0x3cU, 0x9fU, 0xa8U,
    0x51U, 0xa3U, 0x40U, 0x8fU, 0x92U, 0x9dU, 0x38U, 0xf5U,
    0xbcU, 0xb6U, 0xdaU, 0x21U, 0x10U, 0xffU, 0xf3U, 0xd2U,
    0xcdU, 0x0cU, 0x13U, 0xecU, 0x5fU, 0x97U, 0x44U, 0x17U,
    0xc4U, 0xa7U, 0x7eU, 0x3dU, 0x64U, 0x5dU, 0x19U, 0x73U,
    0x60U, 0x81U, 0x4fU, 0xdcU, 0x22U, 0x2aU, 0x90U, 0x88U,
    0x46U, 0xeeU, 0xb8U, 0x14U, 0xdeU, 0x5eU, 0x0bU, 0xdbU,
    0xe0U, 0x32U, 0x3aU, 0x0aU, 0x49U, 0x06U, 0x24U, 0x5cU,
    0xc2U, 0xd3U, 0xacU, 0x62U, 0x91U, 0x95U, 0xe4U, 0x79U,
    0xe7U, 0xc8U, 0x37U, 0x6dU, 0x8dU, 0xd5U, 0x4eU, 0xa9U,
    0x6cU, 0x56U, 0xf4U, 0xeaU, 0x65U, 0x7aU, 0xaeU, 0x08U,
    0xbaU, 0x78U, 0x25U, 0x2eU, 0x1cU, 0xa6U, 0xb4U, 0xc6U,
    0xe8U, 0xddU, 0x74U, 0x1fU, 0x4bU, 0xbdU, 0x8bU, 0x8aU,
    0x70U, 0x3eU, 0xb5U, 0x66U, 0x48U, 0x03U, 0xf6U, 0x0eU,
    0x61U, 0x35U, 0x57U, 0xb9U, 0x86U, 0xc1U, 0x1dU, 0x9eU,
    0xe1U, 0xf8U, 0x98U, 0x11U, 0x69U, 0xd9U, 0x8eU, 0x94U,
    0x9bU, 0x1eU, 0x87U, 0xe9U, 0xceU, 0x55U, 0x28U, 0xdfU,
    0x8cU, 0xa1U, 0x89U, 0x0dU, 0xbfU, 0xe6U, 0x42U, 0x68U,
    0x41U, 0x99U, 0x2dU, 0x0fU, 0xb0U, 0x54U, 0xbbU, 0x16U
};

static uint8_t aes_mul2(uint8_t x) {
    return (uint8_t)((x << 1U) ^ (((x >> 7U) & 1U) * 0x1BU));
}

static rf24_err_t mock_rf24_aes(void *ctx, const uint8_t key[RF24_KEY_LEN], const uint8_t in[RF24_KEY_LEN], uint8_t out[RF24_KEY_LEN]) {
    static const uint8_t rcon[10] = { 0x01U, 0x02U, 0x04U, 0x08U, 0x10U, 0x20U, 0x40U, 0x80U, 0x1BU, 0x36U };
    uint8_t rk[176];
    uint8_t st[16];
    uint8_t round;
    uint8_t i;

    (void)ctx;
    if (g_rf24_mock.fail_aes) {
        return RF24_ERR_CRYPTO_FAIL;
    }
    memcpy(rk, key, 16U);
    for (round = 0U; round < 10U; round++) {
        uint8_t *prev = &rk[round * 16U];
        uint8_t *cur = &rk[(round + 1U) * 16U];
        cur[0] = (uint8_t)(prev[0] ^ s_aes_sbox[prev[13]] ^ rcon[round]);
        cur[1] = (uint8_t)(prev[1] ^ s_aes_sbox[prev[14]]);
        cur[2] = (uint8_t)(prev[2] ^ s_aes_sbox[prev[15]]);
        cur[3] = (uint8_t)(prev[3] ^ s_aes_sbox[prev[12]]);
        for (i = 4U; i < 16U; i++) {
            cur[i] = (uint8_t)(prev[i] ^ cur[i - 4U]);
        }
    }
    for (i = 0U; i < 16U; i++) {
        st[i] = (uint8_t)(in[i] ^ rk[i]);
    }
    for (round = 1U; round <= 10U; round++) {
        uint8_t tmp[16];
        for (i = 0U; i < 16U; i++) {
            st[i] = s_aes_sbox[st[i]];
        }
        tmp[0] = st[0]; tmp[1] = st[5]; tmp[2] = st[10]; tmp[3] = st[15];
        tmp[4] = st[4]; tmp[5] = st[9]; tmp[6] = st[14]; tmp[7] = st[3];
        tmp[8] = st[8]; tmp[9] = st[13]; tmp[10] = st[2]; tmp[11] = st[7];
        tmp[12] = st[12]; tmp[13] = st[1]; tmp[14] = st[6]; tmp[15] = st[11];
        if (round < 10U) {
            for (i = 0U; i < 16U; i += 4U) {
                uint8_t a = tmp[i], b = tmp[i + 1U], c = tmp[i + 2U], d = tmp[i + 3U];
                uint8_t t = (uint8_t)(a ^ b ^ c ^ d);
                st[i] = (uint8_t)(a ^ t ^ aes_mul2((uint8_t)(a ^ b)));
                st[i + 1U] = (uint8_t)(b ^ t ^ aes_mul2((uint8_t)(b ^ c)));
                st[i + 2U] = (uint8_t)(c ^ t ^ aes_mul2((uint8_t)(c ^ d)));
                st[i + 3U] = (uint8_t)(d ^ t ^ aes_mul2((uint8_t)(d ^ a)));
            }
        } else {
            memcpy(st, tmp, 16U);
        }
        for (i = 0U; i < 16U; i++) {
            st[i] ^= rk[round * 16U + i];
        }
    }
    memcpy(out, st, 16U);
    return RF24_OK;
}

static rf24_err_t mock_rf24_rng(void *ctx, uint8_t *out, size_t len) {
    size_t i;
    (void)ctx;
    for (i = 0U; i < len; ++i) {
        out[i] = (uint8_t)(i + 1U);
    }
    return RF24_OK;
}

static rf24_err_t mock_rf24_wipe(void *ctx) {
    (void)ctx;
    g_rf24_mock.has_nv = false;
    memset(&g_rf24_mock.nv, 0xFF, sizeof(g_rf24_mock.nv));
    return RF24_OK;
}

static rf24_err_t mock_rf24_prepare(void *ctx) {
    (void)ctx;
    return RF24_OK;
}
#endif

static uint32_t mock_rf24_now_ms(void *ctx) {
    (void)ctx;
    return g_rf24_mock.now_ms;
}

static rf24_err_t mock_rf24_load(void *ctx, rf24_nv_state_t *out) {
    (void)ctx;
    if (!g_rf24_mock.has_nv) {
        memset(out, 0xFF, sizeof(*out));
        return RF24_OK;
    }
    *out = g_rf24_mock.nv;
    return RF24_OK;
}

static rf24_err_t mock_rf24_save(void *ctx, const rf24_nv_state_t *in) {
    (void)ctx;
    g_rf24_mock.nv = *in;
    g_rf24_mock.has_nv = true;
    return RF24_OK;
}

void nrf51_hal_start_lfclk_rc(void) {
    g_rf24_mock.lfclk_starts++;
}

bool nrf51_hal_nv_boot_rf24(void) {
    return g_rf24_mock.nv_boot_rf24 || (g_rf24_mock.has_nv && g_rf24_mock.nv.mode_rf24 != 0U);
}

void nrf51_hal_bind(rf24_hal_t *hal, nrf51_hal_ctx_t *ctx) {
    memset(hal, 0, sizeof(*hal));
    memset(ctx, 0, sizeof(*ctx));
    hal->ctx = ctx;
    hal->set_channel = mock_rf24_set_channel;
    hal->set_tx_addr = mock_rf24_set_tx_addr;
    hal->set_radio_cfg = mock_rf24_set_cfg;
    hal->tx_packet = mock_rf24_tx;
    hal->tx_idle = mock_rf24_tx_idle;
#if !RF24_RECEIVER_OLD
    hal->aes128_ecb_encrypt = mock_rf24_aes;
    hal->random_bytes = mock_rf24_rng;
    hal->store_wipe = mock_rf24_wipe;
    hal->store_prepare = mock_rf24_prepare;
#endif
    hal->now_ms = mock_rf24_now_ms;
    hal->store_load = mock_rf24_load;
    hal->store_save = mock_rf24_save;
}
#endif
