#ifndef PROTOCOL_VIAL_HID_H
#define PROTOCOL_VIAL_HID_H

#include <stdbool.h>
#include <stdint.h>
#include "board.h"
#include "hal/fault_guard.h"
#include "hal/flash_store.h"
#include "keyboard/power_save.h"
#include "protocol/ble_bridge.h"
#include "protocol/radio_link.h"

#define VIAL_UNLOCK_TIMEOUT_MS         60000UL
#define VIAL_UNLOCK_HOLD_MS            2000UL
#define VIAL_UNLOCK_ATTEMPT_TIMEOUT_MS 10000UL
#define VIAL_UNLOCK_COUNTER_MAX        20U

#define VIAL_LOCAL_UNLOCK_CHORD_STARTED 0x01U
#define VIAL_LOCAL_UNLOCK_TRIGGERED     0x02U

#define VIAL_RADIO_INFO    0x00U
#define VIAL_RADIO_OPEN    0x01U
#define VIAL_RADIO_CONFIRM 0x02U
#define VIAL_RADIO_SEND    0x03U
#define VIAL_RADIO_CLOSE   0x04U
#define VIAL_RADIO_NONE    0xFEU
#define VIAL_RADIO_POLL    0xFFU

#ifndef FW_GIT_HASH
#define FW_GIT_HASH "00000000"
#endif

typedef struct {
    uint32_t uptime_ms;
    uint32_t sysclk_mhz;
    uint16_t matrix_bits[MATRIX_ROWS];
    uint32_t ble_tx_frames;
    uint32_t uart_rx_total;
    uint8_t uart_last_rx[16];
    uint8_t uart_last_rx_len;
    uint16_t nv_slots_used;
    uint8_t batt_pct;
    uint16_t batt_vdda_mv;
    uint16_t batt_vref_raw;
    uint32_t batt_sample_count;
    uint8_t last_ble_tx_pct;
    bool batt_calibrated;
    fault_guard_snapshot_t fault;
    bool ble_name_known;
    uint8_t ble_name[BLE_BRIDGE_NAME_MAX];
    bool radio_info_known;
    uint8_t radio_info[BLE_BRIDGE_RADIO_INFO_LEN];
    const radio_link_t *radio;
} vial_telemetry_view_t;

typedef struct {
    bool req_save_nv;
    bool req_save_nv_deferred;
    bool req_factory_reset;
    bool req_bootloader;
    bool req_reboot;
    bool req_identify;
    bool req_set_override;
    uint8_t override_val;
    bool req_ble_cmd;
    uint8_t ble_cmd;
    bool req_ble_name;
    uint8_t ble_name_op;
    uint8_t ble_name[BLE_BRIDGE_NAME_MAX];
    uint8_t radio_op;
    uint8_t radio_type;
    uint8_t radio_len;
    uint8_t radio_payload[RADIO_LINK_PAYLOAD_MAX];
    uint8_t req_soft_lock;
    bool req_batt_sample;
    bool req_led_test;
    uint8_t led_test_mask;
    uint16_t led_test_ms;
#ifdef DEBUG_SYNTH_KEY
    bool req_synth_key;
    uint8_t synth_mods;
    uint8_t synth_kc;
    uint16_t synth_ms;
#endif
} vial_actions_t;

void vial_hid_init(void);
void vial_hid_force_lock(void);
void vial_hid_tick(uint32_t now_ms);
bool vial_hid_is_unlocked(void);
bool vial_hid_is_unlocked_at(uint32_t now_ms);
#if ENABLE_VIA
uint8_t vial_hid_poll_local_unlock(const uint16_t matrix_bits[MATRIX_ROWS], bool usb_allowed, uint32_t now_ms);
#endif
void vial_hid_process_packet(
    const uint8_t rx[32],
    uint8_t tx[32],
    mtkb60ble_nv_config_t *nv_cfg,
    const power_save_ctx_t *pwr,
    const vial_telemetry_view_t *view,
    vial_actions_t *actions
);

#endif
