#ifndef TEST_STUB_SD_MOCK_H
#define TEST_STUB_SD_MOCK_H

#include <stdbool.h>
#include <stdint.h>
#include "ble.h"
#include "nrf.h"
#include "nrf_error.h"
#include "nrf_nvic.h"
#include "nrf_sdm.h"
#include "nrf_soc.h"

#if defined(ENABLE_RF24) && ENABLE_RF24
#include "nrf51_hal.h"
#endif

typedef struct {
    uint16_t handle;
    uint16_t len;
    uint8_t data[16];
} sd_mock_hvx_record_t;

typedef struct {
    uint16_t svc_handle;
    uint16_t uuid;
    uint16_t val_handle;
    uint16_t cccd_handle;
    uint16_t max_len;
    uint8_t props_read;
    uint8_t props_write_wo_resp;
    uint8_t props_write;
    uint8_t props_notify;
    uint8_t read_sm;
    uint8_t read_lv;
    uint8_t write_sm;
    uint8_t write_lv;
    bool has_cccd;
    uint8_t cccd_read_sm;
    uint8_t cccd_read_lv;
    uint8_t cccd_write_sm;
    uint8_t cccd_write_lv;
} sd_mock_char_record_t;

typedef struct {
    uint16_t char_handle;
    uint16_t uuid;
    uint16_t len;
    uint8_t data[4];
} sd_mock_desc_record_t;

typedef struct {
    bool sd_enabled;
    uint32_t sd_disable_calls;
    uint32_t dcdc_mode_set_calls;
    uint32_t last_dcdc_mode;
    uint32_t power_mode_set_calls;
    uint32_t last_power_mode;
    uint32_t nvic_enabled_mask;
    uint32_t nvic_enable_calls[32];
    uint32_t nvic_disable_calls[32];
    uint8_t adv_data[31];
    uint8_t adv_data_len;
    uint32_t adv_data_set_calls;
    bool adv_running;
    bool adv_fast;
    bool defer_disconnect_evt;
    uint32_t sd_enable_err;
    uint32_t tx_power_err;
    uint32_t adv_start_err;
    uint32_t adv_start_calls;
    uint32_t adv_stop_calls;
    uint32_t addr_set_calls;
    uint32_t dev_name_set_calls;
    uint32_t hvx_err;
    uint32_t hvx_calls;
    sd_mock_hvx_record_t hvx_log[32];
    uint16_t hvx_log_cnt;
    uint32_t disconnect_calls;
    uint32_t conn_param_update_calls;
    uint8_t last_sec_status;
    uint32_t sec_params_reply_calls;
    uint32_t sec_info_reply_calls;
    bool sec_info_reply_had_enc;
    uint32_t sys_attr_get_calls;
    uint32_t sys_attr_set_calls;
    uint8_t stored_sys_attr[64];
    uint16_t stored_sys_attr_len;
    uint32_t nvic_reset_calls;
    uint32_t sd_reset_calls;
    ble_gap_addr_t gap_addr;
    uint8_t dev_name[32];
    uint16_t dev_name_len;
    uint16_t h_batt_val;
    uint16_t h_batt_cccd;
    uint16_t h_proto_mode_val;
    uint16_t h_boot_in_val;
    uint16_t h_boot_in_cccd;
    uint16_t h_boot_out_val;
    uint16_t h_kbd_in_val;
    uint16_t h_kbd_in_cccd;
    uint16_t h_kbd_out_val;
    uint16_t h_sys_in_val;
    uint16_t h_sys_in_cccd;
    uint16_t h_cons_in_val;
    uint16_t h_cons_in_cccd;
    uint8_t cccd[64][2];
    uint8_t report_map[128];
    uint16_t report_map_len;
    uint16_t svc_uuids[8];
    uint16_t svc_handles[8];
    uint16_t svc_cnt;
    sd_mock_char_record_t chars[16];
    uint16_t char_cnt;
    sd_mock_desc_record_t descs[8];
    uint16_t desc_cnt;
    ble_enable_params_t ble_enable_params;
    ble_gap_conn_params_t ppcp;
    uint32_t ppcp_set_calls;
    ble_gap_sec_params_t last_sec_params;
    ble_gap_enc_info_t last_sec_info_enc;
    ble_gap_sec_keyset_t last_keyset;
} sd_mock_state_t;

extern sd_mock_state_t g_sd_mock;

void sd_mock_reset(void);
void sd_mock_push_ble_evt(const ble_evt_t *evt);
void sd_mock_push_sys_evt(uint32_t sys_evt);
void sd_mock_set_cccd(uint16_t cccd_handle, uint16_t val);
void sd_mock_populate_peer_keys(
    const uint8_t ltk[16],
    uint16_t ediv,
    const uint8_t rand8[8],
    const uint8_t peer_addr[6],
    const uint8_t irk[16]
);

#if defined(ENABLE_RF24) && ENABLE_RF24
typedef struct {
    bool nv_boot_rf24;
    bool has_nv;
    bool fail_aes;
    rf24_nv_state_t nv;
    uint32_t lfclk_starts;
    uint32_t tx_calls;
    uint8_t last_tx[32];
    uint8_t last_tx_len;
    rf24_err_t next_tx_err;
    uint8_t ack_payload[32];
    uint8_t ack_len;
    uint32_t now_ms;
} rf24_mock_env_t;

extern rf24_mock_env_t g_rf24_mock;

void rf24_mock_reset(void);
#endif

#endif
