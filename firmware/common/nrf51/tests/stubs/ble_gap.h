#ifndef TEST_STUB_BLE_GAP_H
#define TEST_STUB_BLE_GAP_H

#include <stdint.h>
#include "ble_types.h"

#define BLE_GAP_ADDR_TYPE_RANDOM_STATIC 0x01U
#define BLE_GAP_ADDR_CYCLE_MODE_NONE 0x00U
#define BLE_GAP_AD_TYPE_FLAGS 0x01U
#define BLE_GAP_AD_TYPE_16BIT_SERVICE_UUID_COMPLETE 0x03U
#define BLE_GAP_AD_TYPE_COMPLETE_LOCAL_NAME 0x09U
#define BLE_GAP_AD_TYPE_APPEARANCE 0x19U
#define BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE 0x06U
#define BLE_GAP_ADV_TYPE_ADV_IND 0x00U
#define BLE_GAP_ADV_MAX_SIZE 31
#define BLE_GAP_ADV_FP_ANY 0x00U
#define BLE_GAP_IO_CAPS_NONE 0x03U
#define BLE_GAP_SEC_STATUS_SUCCESS 0x00U
#define BLE_GAP_SEC_STATUS_PAIRING_NOT_SUPP 0x85U
#define BLE_GAP_TIMEOUT_SRC_ADVERTISING 0x00U

#define BLE_GAP_EVT_CONNECTED 0x10U
#define BLE_GAP_EVT_DISCONNECTED 0x11U
#define BLE_GAP_EVT_CONN_PARAM_UPDATE_REQUEST 0x12U
#define BLE_GAP_EVT_SEC_PARAMS_REQUEST 0x13U
#define BLE_GAP_EVT_SEC_INFO_REQUEST 0x14U
#define BLE_GAP_EVT_CONN_SEC_UPDATE 0x18U
#define BLE_GAP_EVT_TIMEOUT 0x1AU
#define BLE_GAP_EVT_AUTH_STATUS 0x19U

typedef struct {
    uint8_t addr_id_peer : 1;
    uint8_t addr_type : 7;
    uint8_t addr[6];
} ble_gap_addr_t;

typedef struct {
    uint8_t sm : 4;
    uint8_t lv : 4;
} ble_gap_conn_sec_mode_t;

#define BLE_GAP_CONN_SEC_MODE_SET_NO_ACCESS(ptr) do { (ptr)->sm = 0U; (ptr)->lv = 0U; } while (0)
#define BLE_GAP_CONN_SEC_MODE_SET_OPEN(ptr) do { (ptr)->sm = 1U; (ptr)->lv = 1U; } while (0)
#define BLE_GAP_CONN_SEC_MODE_SET_ENC_NO_MITM(ptr) do { (ptr)->sm = 1U; (ptr)->lv = 2U; } while (0)

typedef struct {
    uint8_t type;
    void *p_peer_addr;
    uint8_t fp;
    void *p_whitelist;
    uint16_t interval;
    uint16_t timeout;
} ble_gap_adv_params_t;

typedef struct {
    uint16_t min_conn_interval;
    uint16_t max_conn_interval;
    uint16_t slave_latency;
    uint16_t conn_sup_timeout;
} ble_gap_conn_params_t;

typedef struct {
    uint8_t enc : 1;
    uint8_t id : 1;
} ble_gap_sec_kdist_t;

typedef struct {
    uint8_t bond : 1;
    uint8_t mitm : 1;
    uint8_t lesc : 1;
    uint8_t keypress : 1;
    uint8_t io_caps : 3;
    uint8_t oob : 1;
    uint8_t min_key_size;
    uint8_t max_key_size;
    ble_gap_sec_kdist_t kdist_own;
    ble_gap_sec_kdist_t kdist_peer;
} ble_gap_sec_params_t;

typedef struct {
    uint16_t ediv;
    uint8_t rand[8];
} ble_gap_master_id_t;

typedef struct {
    uint8_t ltk[16];
    uint8_t lesc : 1;
    uint8_t auth : 1;
    uint8_t ltk_len : 6;
} ble_gap_enc_info_t;

typedef struct {
    ble_gap_enc_info_t enc_info;
    ble_gap_master_id_t master_id;
} ble_gap_enc_key_t;

typedef struct {
    uint8_t irk[16];
} ble_gap_id_info_t;

typedef struct {
    ble_gap_id_info_t id_info;
    ble_gap_addr_t id_addr_info;
} ble_gap_id_key_t;

typedef struct {
    struct {
        ble_gap_enc_key_t *p_enc_key;
    } keys_own;
    struct {
        ble_gap_id_key_t *p_id_key;
    } keys_peer;
} ble_gap_sec_keyset_t;

typedef struct {
    ble_gap_conn_sec_mode_t sec_mode;
    uint8_t encr_key_size;
} ble_gap_conn_sec_t;

typedef struct {
    ble_gap_sec_params_t peer_params;
} ble_gap_evt_sec_params_request_t;

typedef struct {
    ble_gap_addr_t peer_addr;
    ble_gap_master_id_t master_id;
    uint8_t enc_info : 1;
    uint8_t id_info : 1;
    uint8_t sign_info : 1;
} ble_gap_evt_sec_info_request_t;

typedef struct {
    uint8_t auth_status;
    uint8_t error_src;
    uint8_t bonded : 1;
} ble_gap_evt_auth_status_t;

typedef struct {
    ble_gap_conn_sec_t conn_sec;
} ble_gap_evt_conn_sec_update_t;

typedef struct {
    uint8_t src;
} ble_gap_evt_timeout_t;

typedef struct {
    ble_gap_conn_params_t conn_params;
} ble_gap_evt_conn_param_update_request_t;

typedef struct {
    uint16_t conn_handle;
    union {
        ble_gap_evt_timeout_t timeout;
        ble_gap_evt_sec_params_request_t sec_params_request;
        ble_gap_evt_sec_info_request_t sec_info_request;
        ble_gap_evt_auth_status_t auth_status;
        ble_gap_evt_conn_sec_update_t conn_sec_update;
        ble_gap_evt_conn_param_update_request_t conn_param_update_request;
    } params;
} ble_gap_evt_t;

uint32_t sd_ble_gap_address_set(uint8_t addr_cycle_mode, const ble_gap_addr_t *p_addr);
uint32_t sd_ble_gap_device_name_set(const ble_gap_conn_sec_mode_t *p_write_perm, const uint8_t *p_dev_name, uint16_t len);
uint32_t sd_ble_gap_adv_data_set(const uint8_t *p_data, uint8_t dlen, const uint8_t *p_sr_data, uint8_t srdlen);
uint32_t sd_ble_gap_adv_start(const ble_gap_adv_params_t *p_adv_params);
uint32_t sd_ble_gap_adv_stop(void);
uint32_t sd_ble_gap_disconnect(uint16_t conn_handle, uint8_t hci_status_code);
uint32_t sd_ble_gap_tx_power_set(int8_t tx_power);
uint32_t sd_ble_gap_appearance_set(uint16_t appearance);
uint32_t sd_ble_gap_ppcp_set(const ble_gap_conn_params_t *p_conn_params);
uint32_t sd_ble_gap_conn_param_update(uint16_t conn_handle, const ble_gap_conn_params_t *p_conn_params);
uint32_t sd_ble_gap_sec_params_reply(uint16_t conn_handle, uint8_t sec_status, const ble_gap_sec_params_t *p_sec_params, const ble_gap_sec_keyset_t *p_sec_keyset);
uint32_t sd_ble_gap_sec_info_reply(uint16_t conn_handle, const ble_gap_enc_info_t *p_enc_info, const void *p_id_info, const void *p_sign_info);

#endif
