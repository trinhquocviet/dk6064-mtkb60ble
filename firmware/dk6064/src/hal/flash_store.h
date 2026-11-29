#ifndef HAL_FLASH_STORE_H
#define HAL_FLASH_STORE_H

#include <stdbool.h>
#include <stdint.h>
#include "board_dk6064.h"

#define DK6064_NV_MAGIC    0x444B3634UL /* "DK64" */
#define DK6064_NV_VERSION  4U /* v4: Vial 6 keycode numbering + host_mode */

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;
    uint16_t version;
    uint16_t layout_options;
    uint16_t light_stop_ms;
    uint16_t deep_sleep_sec;
    uint16_t ble_wake_ms;
    uint8_t  led_flags;
    uint8_t  host_mode; /* 0 = HOST_VIAL (default), 1 = HOST_VIA */
    uint16_t keymap[KEYMAP_LAYERS][MATRIX_ROWS][MATRIX_COLS];
    uint16_t reserved2; /* keeps total size 4-byte aligned (772 bytes) */
    uint32_t crc32;
} dk6064_nv_config_t;

void flash_store_load(dk6064_nv_config_t *cfg, const dk6064_nv_config_t *defaults);
bool flash_store_save(const dk6064_nv_config_t *cfg);
bool flash_store_erase_all(void);
uint32_t flash_store_crc32(const uint8_t *data, uint32_t len);
uint16_t flash_store_slot_count(void);

#ifdef HOST_TEST
void flash_store_test_reset_backing(void);
void flash_store_test_write_raw_slot(uint16_t slot_idx, const dk6064_nv_config_t *raw_slot);
#endif

#endif /* HAL_FLASH_STORE_H */
