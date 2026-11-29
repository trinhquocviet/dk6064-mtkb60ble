#ifndef HAL_FLASH_STORE_H
#define HAL_FLASH_STORE_H

#include <stdbool.h>
#include <stdint.h>
#include "board_mtkb60ble.h"

#define MTKB60BLE_NV_MAGIC    0x4D543630UL /* "MT60" */
#define MTKB60BLE_NV_VERSION  2U

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;
    uint16_t version;
    uint16_t layout_options;
    uint16_t light_stop_ms;
    uint16_t deep_sleep_sec;
    uint16_t ble_wake_ms;
    uint8_t  led_flags;
    uint8_t  host_mode; /* 0 = HOST_VIAL (proto 9), 1 = HOST_VIA (proto 13) */
    uint16_t keymap[KEYMAP_LAYERS][MATRIX_ROWS][MATRIX_COLS];
    uint16_t reserved2; /* keeps total size 4-byte aligned (772 bytes) */
    uint32_t crc32;
} mtkb60ble_nv_config_t;

_Static_assert(sizeof(mtkb60ble_nv_config_t) == 772U, "NV slot size must stay 772 bytes");

void flash_store_load(mtkb60ble_nv_config_t *cfg, const mtkb60ble_nv_config_t *defaults);
bool flash_store_save(const mtkb60ble_nv_config_t *cfg);
bool flash_store_erase_all(void);
uint32_t flash_store_crc32(const uint8_t *data, uint32_t len);
uint16_t flash_store_slot_count(void);

#ifdef HOST_TEST
void flash_store_test_reset_backing(void);
void flash_store_test_write_raw_slot(uint16_t slot_idx, const mtkb60ble_nv_config_t *raw_slot);
void flash_store_test_write_raw_bytes(uint32_t offset, const uint8_t *data, uint32_t len);
uint8_t flash_store_test_read_raw_byte(uint32_t offset);
#endif

#endif /* HAL_FLASH_STORE_H */
