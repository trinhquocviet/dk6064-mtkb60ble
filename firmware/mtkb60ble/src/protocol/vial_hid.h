#ifndef PROTOCOL_VIAL_HID_H
#define PROTOCOL_VIAL_HID_H

#include <stdbool.h>
#include <stdint.h>
#include "hal/adc_batt.h"
#include "hal/flash_store.h"
#include "keyboard/power_save.h"

typedef struct {
    bool     req_bootloader;
    bool     req_ee_reset;
    bool     req_save_nv;
    bool     req_save_nv_deferred;
    bool     has_override_cmd;
    uint8_t  override_cmd;
    bool     has_ble_cmd;
    uint8_t  ble_cmd;
    bool     has_test_key;
    uint8_t  test_mods;
    uint8_t  test_keycode;
    bool     has_soft_lock_cmd;
    bool     soft_lock_enable;
    bool     has_host_mode_cmd;
    uint8_t  host_mode;
    bool     req_identify;
} vial_actions_t;

typedef struct {
    uint32_t uptime_ms;
    uint8_t  sysclk_mhz;
    bool     wk_pin;
    uint32_t ble_tx_frames;
    uint32_t uart_rx_total;
    uint16_t nv_slots_used;
    const uint16_t *live_matrix;
    uint8_t  last_rx_bytes[16];
    uint8_t  last_rx_count;
    const adc_batt_state_t *batt;
    /* rx[2]: 1 = normal burst, 2 = diagnostic probe with PB0 pull-up, 3 = with PB0 pull-down */
    void (*refresh_batt)(uint8_t mode);
    /* 0xFD 0x09 GET_FAULT: RTC BKP1R..BKP4R (fault guard); NULL on host */
    void (*get_fault)(uint32_t out_bkp[4]);
    /* 0xFD 0x0A LED_TEST: rx[2] = mask, rx[3] = seconds (0 = release) */
    void (*led_test)(uint8_t mask, uint8_t seconds);
    /* 0xFD 0x0C ADC_PROBE: rx[2] = sample-time code, rx[3] = pull (0 analog, 1 PU, 2 PD) */
    void (*adc_probe)(uint8_t smp, uint8_t pull, uint16_t out[3]);
} vial_telemetry_view_t;

void vial_hid_process_packet(const uint8_t rx[32],
                             uint8_t tx[32],
                             mtkb60ble_nv_config_t *nv_cfg,
                             const power_save_ctx_t *pwr,
                             const vial_telemetry_view_t *view,
                             vial_actions_t *actions);

#endif /* PROTOCOL_VIAL_HID_H */
