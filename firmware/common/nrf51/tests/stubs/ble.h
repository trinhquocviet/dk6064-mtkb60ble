#ifndef TEST_STUB_BLE_H
#define TEST_STUB_BLE_H

#include <stdint.h>
#include "ble_gap.h"
#include "ble_gatts.h"
#include "ble_hci.h"
#include "ble_types.h"

#define BLE_EVT_TX_COMPLETE 0x01U

typedef struct {
    struct {
        uint8_t vs_uuid_count;
    } common_enable_params;
    struct {
        uint8_t periph_conn_count;
        uint8_t central_conn_count;
        uint8_t central_sec_count;
    } gap_enable_params;
    struct {
        uint8_t service_changed;
        uint16_t attr_tab_size;
    } gatts_enable_params;
} ble_enable_params_t;

typedef struct {
    uint16_t evt_id;
    uint16_t evt_len;
} ble_evt_hdr_t;

typedef struct {
    ble_evt_hdr_t header;
    union {
        ble_gap_evt_t gap_evt;
        ble_gatts_evt_t gatts_evt;
    } evt;
} ble_evt_t;

uint32_t sd_ble_enable(const ble_enable_params_t *p_ble_enable_params, uint32_t *p_app_ram_base);
uint32_t sd_ble_evt_get(uint8_t *p_dest, uint16_t *p_len);

#endif
