#ifndef HAL_FLASH_STORE_H
#define HAL_FLASH_STORE_H

#include <stdbool.h>
#include <stdint.h>
#include "board.h"

#ifndef NV_MAGIC
#define NV_MAGIC               0x4D543630UL
#endif
#define NV_VERSION             5U
#define NV_VERSION_FLAT_LAYOUT 4U
#define NV_VERSION_EAGER_DEF   3U
#define MTKB60BLE_NV_VERSION   NV_VERSION
#define NV_SLOT_SIZE           1280U
#define NV_SLOT_COUNT          12U
#define NV_CRC_WORDS           319U
#define NV_MACRO_COUNT         8U
#define NV_MACRO_BUF_SIZE      256U
#define NV_TAP_DANCE_COUNT     8U
#define NV_COMBO_COUNT         8U
#define NV_KEY_OVERRIDE_COUNT  4U
#define NV_ALT_REPEAT_COUNT    4U
#define NV_KEYMAP_BYTES        750U

#define NV_HOST_VIAL           0U
#define NV_HOST_VIA            1U

#ifndef NV_DEFAULT_LAYOUT_OPT
#define NV_DEFAULT_LAYOUT_OPT  0x0008U
#endif
#ifndef NV_MIGRATE_LAYOUT_OPT
#define NV_MIGRATE_LAYOUT_OPT(old) (old)
#endif
#define NV_DEFAULT_LED_FLAGS   0x07U
#define NV_DEFAULT_DEBOUNCE_MS 5U
#define NV_DEFAULT_DEB_FLAGS   0x00U
#define NV_DEFAULT_COMBO_TERM  50U
#define NV_DEFAULT_TAP_TERM    200U
#define NV_DEFAULT_MAGIC_FLAGS 0x00000080UL

typedef struct __attribute__((packed)) {
    uint16_t on_tap;
    uint16_t on_hold;
    uint16_t on_double_tap;
    uint16_t on_tap_hold;
    uint16_t tapping_term;
} vial_tap_dance_t;

typedef struct __attribute__((packed)) {
    uint16_t keys[4];
    uint16_t output;
} vial_combo_t;

typedef struct __attribute__((packed)) {
    uint16_t trigger, replacement, layers;
    uint8_t trigger_mods, negative_mod_mask, suppressed_mods, options;
} vial_key_override_t;

typedef struct __attribute__((packed)) {
    uint16_t keycode, alt_keycode;
    uint8_t allowed_mods, options;
} vial_alt_repeat_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version, layout_options;
    uint16_t light_stop_ms, deep_sleep_sec, ble_wake_ms;
    uint8_t led_flags, host_mode, debounce_ms, debounce_flags;
    uint8_t qsid_01_grave_esc;
    uint8_t qsid_08_taphold_flags;
    uint16_t qsid_02_combo_term_ms;
    uint16_t qsid_07_tapping_term_ms;
    uint32_t qsid_21_magic;
    uint8_t qsid_22_permissive_hold;
    uint8_t hdr_pad[3];
    uint16_t keymap[KEYMAP_LAYERS][MATRIX_ROWS][MATRIX_COLS];
    uint8_t macro_buf[NV_MACRO_BUF_SIZE];
    vial_tap_dance_t tap_dances[NV_TAP_DANCE_COUNT];
    vial_combo_t combos[NV_COMBO_COUNT];
    vial_key_override_t key_overrides[NV_KEY_OVERRIDE_COUNT];
    vial_alt_repeat_t alt_repeats[NV_ALT_REPEAT_COUNT];
    uint16_t slow_idle_sec;
    uint8_t reserved[12];
    uint32_t crc32;
} mtkb60ble_nv_config_t;

_Static_assert(sizeof(vial_tap_dance_t) == 10U, "vial_tap_dance_t must be 10 bytes");
_Static_assert(sizeof(vial_combo_t) == 10U, "vial_combo_t must be 10 bytes");
_Static_assert(sizeof(vial_key_override_t) == 10U, "vial_key_override_t must be 10 bytes");
_Static_assert(sizeof(vial_alt_repeat_t) == 6U, "vial_alt_repeat_t must be 6 bytes");
_Static_assert(sizeof(mtkb60ble_nv_config_t) == NV_SLOT_SIZE, "NV v3 slot must be 1280 bytes");

uint32_t flash_store_crc32(const uint32_t *words, uint32_t word_count);
uint32_t flash_store_compute_crc(const mtkb60ble_nv_config_t *cfg);
uint32_t flash_store_bsy_timeout_iters(uint32_t sysclk_mhz, uint32_t timeout_ms);
uint32_t flash_store_calc_missed_ms(uint32_t elapsed_ms, uint32_t systick_delta_ms);
void flash_store_fill_defaults(mtkb60ble_nv_config_t *cfg);

void flash_store_load(mtkb60ble_nv_config_t *cfg, const mtkb60ble_nv_config_t *defaults);
bool flash_store_save(const mtkb60ble_nv_config_t *cfg);
bool flash_store_compact_if_nearly_full(const mtkb60ble_nv_config_t *cfg);
bool flash_store_erase_all(void);
uint16_t flash_store_slot_count(void);

#ifdef HOST_TEST
void flash_store_test_reset(void);
uint8_t *flash_store_test_raw(void);
uint32_t flash_store_test_erase_count(void);
void flash_store_test_set_fail(bool fail_write);
void flash_store_test_set_erase_fail(bool fail_erase);
void flash_store_test_set_bsy_timeout(bool timeout);
void flash_store_test_fail_after_bytes(uint32_t limit);
uint32_t flash_store_test_max_masked_bytes(void);
void flash_store_test_set_sim_stall_ms(uint32_t erase_ms, uint32_t write_ms);
void flash_store_test_set_sim_systick_ms(uint32_t delta_ms);
uint32_t flash_store_test_scan_count(void);
bool flash_store_test_is_locked(void);
#endif

#endif
