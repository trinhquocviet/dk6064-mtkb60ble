#ifndef TEST_STUB_BLE_GATTS_H
#define TEST_STUB_BLE_GATTS_H

#include <stdint.h>
#include "ble_gap.h"
#include "ble_gatt.h"
#include "ble_types.h"

#define BLE_GATTS_VLOC_USER 0x02U
#define BLE_GATTS_VLOC_STACK 0x01U
#define BLE_GATTS_SRVC_TYPE_PRIMARY 0x01U
#define BLE_GATTS_ATTR_TAB_SIZE_DEFAULT 0x0700U

#define BLE_GATTS_EVT_WRITE 0x50U
#define BLE_GATTS_EVT_SYS_ATTR_MISSING 0x52U

typedef struct {
    uint16_t value_handle;
    uint16_t user_desc_handle;
    uint16_t cccd_handle;
    uint16_t sccd_handle;
} ble_gatts_char_handles_t;

typedef struct {
    ble_gap_conn_sec_mode_t read_perm;
    ble_gap_conn_sec_mode_t write_perm;
    uint8_t vloc : 2;
} ble_gatts_attr_md_t;

typedef struct {
    struct {
        uint8_t read : 1;
        uint8_t write_wo_resp : 1;
        uint8_t write : 1;
        uint8_t notify : 1;
    } char_props;
    const ble_gatts_attr_md_t *p_cccd_md;
} ble_gatts_char_md_t;

typedef struct {
    const ble_uuid_t *p_uuid;
    const ble_gatts_attr_md_t *p_attr_md;
    uint16_t init_len;
    uint16_t max_len;
    uint8_t *p_value;
} ble_gatts_attr_t;

typedef struct {
    uint16_t len;
    uint16_t offset;
    uint8_t *p_value;
} ble_gatts_value_t;

typedef struct {
    uint16_t handle;
    uint8_t type;
    uint16_t offset;
    uint16_t *p_len;
    uint8_t *p_data;
} ble_gatts_hvx_params_t;

typedef struct {
    uint16_t handle;
    uint16_t len;
    uint8_t data[16];
} ble_gatts_evt_write_t;

typedef struct {
    uint16_t conn_handle;
    union {
        ble_gatts_evt_write_t write;
    } params;
} ble_gatts_evt_t;

uint32_t sd_ble_gatts_service_add(uint8_t type, const ble_uuid_t *p_uuid, uint16_t *p_handle);
uint32_t sd_ble_gatts_characteristic_add(uint16_t service_handle, const ble_gatts_char_md_t *p_char_md, const ble_gatts_attr_t *p_attr_char_value, ble_gatts_char_handles_t *p_handles);
uint32_t sd_ble_gatts_descriptor_add(uint16_t char_handle, const ble_gatts_attr_t *p_attr, uint16_t *p_handle);
uint32_t sd_ble_gatts_value_get(uint16_t conn_handle, uint16_t handle, ble_gatts_value_t *p_value);
uint32_t sd_ble_gatts_value_set(uint16_t conn_handle, uint16_t handle, ble_gatts_value_t *p_value);
uint32_t sd_ble_gatts_hvx(uint16_t conn_handle, const ble_gatts_hvx_params_t *p_hvx_params);
uint32_t sd_ble_gatts_sys_attr_get(uint16_t conn_handle, uint8_t *p_sys_attr_data, uint16_t *p_len, uint32_t flags);
uint32_t sd_ble_gatts_sys_attr_set(uint16_t conn_handle, const uint8_t *p_sys_attr_data, uint16_t len, uint32_t flags);

#endif
