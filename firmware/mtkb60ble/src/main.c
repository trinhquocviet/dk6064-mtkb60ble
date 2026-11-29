#include "board_mtkb60ble.h"
#include "hal/adc_batt.h"
#include "hal/fault_guard.h"
#include "hal/image_check.h"
#include "hal/bootloader.h"
#include "hal/clock.h"
#include "hal/flash_store.h"
#include "hal/gpio.h"
#include "hal/rtc_lpm.h"
#include "hal/uart_ble.h"
#include "keyboard/keymap.h"
#include "keyboard/led.h"
#include "keyboard/matrix.h"
#include "keyboard/power_save.h"
#include "protocol/ble_bridge.h"
#include "protocol/usb_descriptors.h"
#include "protocol/vial_hid.h"
#include "stm32f4xx.h"
#include "tusb.h"

#include <string.h>

#define BATT_SAMPLE_PERIOD_MS  60000U
#define NRF_WK_SLEEP_PULSE_MS  50U
#define CAPS_UART_GRACE_MS     200U

static mtkb60ble_nv_config_t s_nv_cfg;
static matrix_debounce_t     s_debounce;
static keymap_state_t        s_keymap_st;
static power_save_ctx_t      s_pwr;
static adc_batt_state_t      s_batt;

static bool     s_usb_started = false;
static bool     s_usb_caps = false;
static bool     s_ble_caps = false;
static uint32_t s_boot_reboot_at_ms = 0U;
static bool     s_boot_reboot_pending = false;
static bool     s_ee_reset_pending = false;
static uint32_t s_ee_reset_at_ms = 0U;
static bool     s_nv_dirty = false;
static uint32_t s_nv_save_at_ms = 0U;
static bool     s_pending_soft_lock = false;
static uint32_t s_pending_soft_lock_ms = 0U;
static bool     s_swallow_until_release = false;
static uint32_t s_last_scan_ms = 0U;
static uint32_t s_last_batt_ms = 0U;
static bool     s_batt_sent_once = false;
static bool     s_uart_rx_hold_active = false;
static uint32_t s_uart_rx_hold_until_ms = 0U;
static bool     s_marked_healthy = false;
static uint16_t s_raw_matrix[MATRIX_ROWS];

/* Non-blocking synthetic keypress state machine (for 0xFD 0x05 remote test) */
static uint8_t  s_synth_stage = 0U;
static uint8_t  s_synth_mods = 0U;
static uint8_t  s_synth_kc = 0U;
static uint32_t s_synth_release_at_ms = 0U;

/* Pending latest-state buffers for Shared HID (EP2 IN) so key-up/media reports are never dropped */
static bool     s_usb_kb_pending = false;
static uint8_t  s_usb_kb_mods = 0U;
static uint8_t  s_usb_kb_keys[6];
static bool     s_usb_cons_pending = false;
static uint16_t s_usb_cons_usage = 0U;
static bool     s_usb_sys_pending = false;
static uint16_t s_usb_sys_usage = 0U;

static void usb_shared_hid_reset(void) {
    s_usb_kb_pending = false;
    s_usb_cons_pending = false;
    s_usb_sys_pending = false;
}

static bool usb_shared_hid_pending(void) {
    return s_usb_kb_pending || s_usb_cons_pending || s_usb_sys_pending;
}

static void usb_shared_hid_pump(void) {
    if (!s_usb_started || !tud_mounted()) return;
    if (!tud_hid_n_ready(ITF_NUM_HID_SHARED)) return;

    bool boot_proto = (tud_hid_n_get_protocol(ITF_NUM_HID_SHARED) == HID_PROTOCOL_BOOT);
    if (s_usb_kb_pending) {
        uint8_t rid = boot_proto ? 0U : REPORT_ID_KEYBOARD;
        if (tud_hid_n_keyboard_report(ITF_NUM_HID_SHARED, rid, s_usb_kb_mods, s_usb_kb_keys)) {
            s_usb_kb_pending = false;
        }
        return;
    }
    if (boot_proto) {
        s_usb_cons_pending = false;
        s_usb_sys_pending = false;
        return;
    }
    if (s_usb_cons_pending) {
        if (tud_hid_n_report(ITF_NUM_HID_SHARED, REPORT_ID_CONSUMER, &s_usb_cons_usage, sizeof(s_usb_cons_usage))) {
            s_usb_cons_pending = false;
        }
        return;
    }
    if (s_usb_sys_pending) {
        if (tud_hid_n_report(ITF_NUM_HID_SHARED, REPORT_ID_SYSTEM, &s_usb_sys_usage, sizeof(s_usb_sys_usage))) {
            s_usb_sys_pending = false;
        }
    }
}

/* Raw HID TX ring buffer so replies are never dropped when EP1 IN is still busy */
#define RAW_TX_QUEUE_CAP 8U
static uint8_t s_raw_tx_q[RAW_TX_QUEUE_CAP][32];
static uint8_t s_raw_tx_head = 0U;
static uint8_t s_raw_tx_tail = 0U;
static uint8_t s_raw_tx_count = 0U;

static void raw_hid_tx_reset(void) {
    s_raw_tx_head = 0U;
    s_raw_tx_tail = 0U;
    s_raw_tx_count = 0U;
}

static void raw_hid_tx_enqueue(const uint8_t pkt[32]) {
    if (s_raw_tx_count >= RAW_TX_QUEUE_CAP) {
        s_raw_tx_tail = (uint8_t)((s_raw_tx_tail + 1U) % RAW_TX_QUEUE_CAP);
        s_raw_tx_count--;
    }
    memcpy(s_raw_tx_q[s_raw_tx_head], pkt, 32U);
    s_raw_tx_head = (uint8_t)((s_raw_tx_head + 1U) % RAW_TX_QUEUE_CAP);
    s_raw_tx_count++;
}

static void raw_hid_tx_pump(void) {
    if (!s_usb_started || !tud_mounted() || s_raw_tx_count == 0U) return;
    if (!tud_hid_n_ready(ITF_NUM_HID_RAW)) return;
    if (tud_hid_n_report(ITF_NUM_HID_RAW, 0U, s_raw_tx_q[s_raw_tx_tail], 32U)) {
        s_raw_tx_tail = (uint8_t)((s_raw_tx_tail + 1U) % RAW_TX_QUEUE_CAP);
        s_raw_tx_count--;
    }
}

void OTG_FS_IRQHandler(void) {
    dcd_int_handler(0U);
}

static void usb_stack_start(void) {
    if (s_usb_started) return;

    gpio_cfg(PIN_USB_DM, GPIO_MODE_AF, GPIO_PULL_NONE, GPIO_SPEED_HIGH, 10U);
    gpio_cfg(PIN_USB_DP, GPIO_MODE_AF, GPIO_PULL_NONE, GPIO_SPEED_HIGH, 10U);

    RCC->AHB2ENR |= RCC_AHB2ENR_OTGFSEN;
    (void)RCC->AHB2ENR;
    RCC->AHB2RSTR |= RCC_AHB2RSTR_OTGFSRST;
    RCC->AHB2RSTR &= ~RCC_AHB2RSTR_OTGFSRST;

    /* PA9 is USART1_TX on MTKB60BLE -> disable hardware VBUS sensing on OTG_FS */
    USB_OTG_FS->GCCFG |= USB_OTG_GCCFG_NOVBUSSENS;
    NVIC_SetPriority(OTG_FS_IRQn, 3U);

    tusb_init();
    USB_OTG_FS->GCCFG |= USB_OTG_GCCFG_NOVBUSSENS;

    s_usb_started = true;
}

static void usb_stack_stop(void) {
    usb_shared_hid_reset();
    raw_hid_tx_reset();
    if (s_usb_started) {
        (void)tud_deinit(0U);
        s_usb_started = false;
    }
    clock_enter_ble_16mhz();
    gpio_cfg(PIN_USB_DM, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    gpio_cfg(PIN_USB_DP, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
}

static void ops_set_clock_usb(void) {
    clock_enter_usb_48mhz();
    usb_stack_start();
}

static void ops_set_clock_ble(void) {
    usb_stack_stop();
}

static void ops_led_lock_pulse(void) {
    led_blink_pattern(2U, 60U, 60U, millis());
}

static uint32_t ops_enter_soft_lock_stop(uint16_t stuck_backoff_sec) {
    uint8_t rm = 0U;
    uint16_t cm = 0U;
    keymap_get_unlock_wake_masks(&s_nv_cfg, &rm, &cm);
    matrix_prepare_stop_wake_masked(rm, cm);
    if (matrix_masked_row_high(rm)) {
        if (stuck_backoff_sec < 2U) stuck_backoff_sec = 2U;
        if (stuck_backoff_sec > 30U) stuck_backoff_sec = 30U;
        return lpm_enter_stop_masked(true, stuck_backoff_sec, false, 0U, 0U);
    }
    return lpm_enter_stop_masked(false, 0U, false, rm, cm);
}

static bool ops_check_unlock_combo(void) {
    matrix_debounce_t db;
    matrix_debounce_init(&db);
    uint32_t start = millis();
    while ((uint32_t)(millis() - start) < 80U) {
        matrix_scan_raw(s_raw_matrix);
        (void)matrix_debounce_step(s_raw_matrix, millis(), &db);
        if (keymap_check_unlock_combo(&s_nv_cfg, db.debounced)) {
            s_swallow_until_release = true;
            return true;
        }
        delay_ms(1U);
    }
    return false;
}

static const power_save_ops_t s_pwr_ops = {
    .set_clock_usb        = ops_set_clock_usb,
    .set_clock_ble        = ops_set_clock_ble,
    .set_wk_pin           = wk_pin_set,
    .delay_ms             = delay_ms,
    .leds_off             = led_all_off,
    .led_wake_pulse       = led_pulse_ble_wake,
    .led_lock_pulse       = ops_led_lock_pulse,
    .enter_stop           = lpm_enter_stop,
    .enter_soft_lock_stop = ops_enter_soft_lock_stop,
    .check_unlock_combo   = ops_check_unlock_combo,
    .now_ms               = millis
};

static void ops_get_fault(uint32_t out_bkp[4]) {
    out_bkp[0] = RTC->BKP1R;
    out_bkp[1] = RTC->BKP2R;
    out_bkp[2] = RTC->BKP3R;
    out_bkp[3] = RTC->BKP4R;
}

static bool     s_led_test_active = false;
static uint8_t  s_led_test_mask = 0U;
static uint32_t s_led_test_until_ms = 0U;

static void ops_led_test(uint8_t mask, uint8_t seconds) {
    s_led_test_mask = mask;
    s_led_test_active = (seconds != 0U);
    s_led_test_until_ms = millis() + (uint32_t)seconds * 1000U;
}

static void ops_adc_probe(uint8_t smp, uint8_t pull, uint16_t out[3]) {
    if (pull == 1U || pull == 2U) {
        gpio_cfg(PIN_BATT_ADC, GPIO_MODE_IN, (pull == 1U) ? GPIO_PULL_UP : GPIO_PULL_DOWN, GPIO_SPEED_LOW, 0U);
    } else {
        gpio_cfg(PIN_BATT_ADC, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    }
    delay_us(500U);
    adc_batt_probe_hw(smp, &out[0], &out[1], &out[2]);
    gpio_cfg(PIN_BATT_ADC, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
}

static void ops_refresh_batt(uint8_t mode) {
    if (mode == 2U || mode == 3U) {
        /* Diagnostic: is PB0 driven by a divider or floating? Sample with internal ~40 kOhm pull.
         * Floating pin -> ~4095 (PU) / ~0 (PD); a real divider barely moves. Restored to Analog after. */
        gpio_cfg(PIN_BATT_ADC, GPIO_MODE_IN, (mode == 2U) ? GPIO_PULL_UP : GPIO_PULL_DOWN, GPIO_SPEED_LOW, 0U);
        delay_us(200U);
        adc_batt_sample_hw(&s_batt);
        gpio_cfg(PIN_BATT_ADC, GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        s_last_batt_ms = millis();
        return;
    }
    adc_batt_sample_hw(&s_batt);
    s_last_batt_ms = millis();
}

static void send_usb_keyboard(uint8_t mods, const uint8_t keys[6]) {
    if (!s_usb_started || !tud_mounted()) return;
    s_usb_kb_mods = mods;
    memcpy(s_usb_kb_keys, keys, 6U);
    s_usb_kb_pending = true;
    usb_shared_hid_pump();
}

static void send_usb_consumer(uint16_t usage) {
    if (!s_usb_started || !tud_mounted()) return;
    s_usb_cons_usage = usage;
    s_usb_cons_pending = true;
    usb_shared_hid_pump();
}

static void send_usb_system(uint16_t usage) {
    if (!s_usb_started || !tud_mounted()) return;
    s_usb_sys_usage = usage;
    s_usb_sys_pending = true;
    usb_shared_hid_pump();
}

static void flush_empty_reports(void) {
    static const uint8_t zero_keys[6] = { 0 };
    if (s_pwr.active_is_usb) {
        send_usb_keyboard(0U, zero_keys);
        send_usb_consumer(0U);
        send_usb_system(0U);
    } else {
        ble_bridge_send_keyboard(0U, zero_keys);
        ble_bridge_send_consumer(0U);
        ble_bridge_send_system(0U);
    }
}

static void synth_key_task(uint32_t now_ms) {
    if (s_synth_stage == 1U) {
        uint8_t keys_down[6] = { s_synth_kc, 0U, 0U, 0U, 0U, 0U };
        if (s_pwr.active_is_usb) {
            if (!s_usb_started || !tud_mounted() || !tud_hid_n_ready(ITF_NUM_HID_SHARED)) {
                return;
            }
            send_usb_keyboard(s_synth_mods, keys_down);
        } else {
            ble_bridge_send_keyboard(s_synth_mods, keys_down);
        }
        s_synth_release_at_ms = now_ms + 20U;
        s_synth_stage = 2U;
        power_save_notify_activity(&s_pwr, now_ms);
    } else if (s_synth_stage == 2U && (int32_t)(now_ms - s_synth_release_at_ms) >= 0) {
        uint8_t keys_up[6] = { 0U, 0U, 0U, 0U, 0U, 0U };
        if (s_pwr.active_is_usb) {
            if (!s_usb_started || !tud_mounted() || !tud_hid_n_ready(ITF_NUM_HID_SHARED)) {
                return;
            }
            send_usb_keyboard(0U, keys_up);
        } else {
            ble_bridge_send_keyboard(0U, keys_up);
        }
        s_synth_stage = 0U;
        power_save_notify_activity(&s_pwr, now_ms);
    }
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                                 hid_report_type_t report_type,
                                 uint8_t *buffer, uint16_t reqlen) {
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)reqlen;
    return 0U;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer, uint16_t bufsize) {
    (void)report_id;
    if (instance == ITF_NUM_HID_SHARED) {
        if (report_type == HID_REPORT_TYPE_OUTPUT && bufsize >= 1U) {
            s_usb_caps = (buffer[0] & KEYBOARD_LED_CAPSLOCK) != 0U;
        }
        return;
    }

    if (instance == ITF_NUM_HID_RAW && bufsize >= 32U) {
        uint8_t tx[32];
        vial_actions_t actions;
        vial_telemetry_view_t view;

        view.uptime_ms = millis();
        view.sysclk_mhz = (uint8_t)(clock_get_sysclk_hz() / 1000000UL);
        view.wk_pin = wk_pin_get();
        view.ble_tx_frames = ble_bridge_get_tx_count();
        view.uart_rx_total = uart_ble_get_rx_total();
        view.nv_slots_used = flash_store_slot_count();
        view.live_matrix = s_debounce.debounced;
        uart_ble_get_last_rx(view.last_rx_bytes, &view.last_rx_count);
        view.batt = &s_batt;
        view.refresh_batt = ops_refresh_batt;
        view.get_fault = ops_get_fault;
        view.led_test = ops_led_test;
        view.adc_probe = ops_adc_probe;

        vial_hid_process_packet(buffer, tx, &s_nv_cfg, &s_pwr, &view, &actions);
        raw_hid_tx_enqueue(tx);
        raw_hid_tx_pump();

        if (actions.req_ee_reset) {
            /* Defer briefly so TinyUSB transmits the 0x0A reply before Sector 3 erase stalls XIP */
            s_ee_reset_pending = true;
            s_ee_reset_at_ms = millis() + 30U;
            s_nv_dirty = false;
        } else if (actions.req_save_nv) {
            /* Defer briefly so TinyUSB transmits the HID IN reply before any Flash program/erase stall */
            s_nv_dirty = true;
            s_nv_save_at_ms = millis() + 30U;
        } else if (actions.req_save_nv_deferred) {
            s_nv_dirty = true;
            s_nv_save_at_ms = millis() + 300U;
        }

        if (actions.has_override_cmd) {
            power_save_set_override(&s_pwr, (transport_override_t)actions.override_cmd, millis(), &s_pwr_ops);
        }
        if (actions.has_ble_cmd) {
            ble_bridge_send_cmd(actions.ble_cmd);
        }
        if (actions.has_test_key) {
            s_synth_mods = actions.test_mods;
            s_synth_kc = actions.test_keycode;
            s_synth_stage = 1U;
        }
        if (actions.has_soft_lock_cmd) {
            s_pending_soft_lock = false;
            if (actions.soft_lock_enable) {
                s_synth_stage = 0U;
                s_swallow_until_release = false;
                flush_empty_reports();
                keymap_state_reset_keys(&s_keymap_st);
                power_save_enter_soft_lock(&s_pwr, millis(), &s_pwr_ops);
            } else if (s_pwr.soft_locked) {
                power_save_exit_soft_lock(&s_pwr, s_nv_cfg.ble_wake_ms, millis(), &s_pwr_ops);
                s_swallow_until_release = false;
                keymap_state_reset_keys(&s_keymap_st);
            }
        }
        if (actions.has_host_mode_cmd) {
            led_blink_pattern(actions.host_mode ? 2U : 1U, 120U, 120U, millis());
        }
        if (actions.req_identify) {
            led_blink_pattern(3U, 120U, 120U, millis());
        }
        if (actions.req_bootloader) {
            s_boot_reboot_pending = true;
            s_boot_reboot_at_ms = millis() + 25U;
        }
    }
}

void tud_hid_report_complete_cb(uint8_t instance, uint8_t const *report, uint16_t len) {
    (void)report;
    (void)len;
    if (instance == ITF_NUM_HID_SHARED) {
        usb_shared_hid_pump();
    } else if (instance == ITF_NUM_HID_RAW) {
        raw_hid_tx_pump();
    }
}

void tud_umount_cb(void) {
    usb_shared_hid_reset();
    raw_hid_tx_reset();
}

bool tud_hid_set_idle_cb(uint8_t instance, uint8_t idle_rate) {
    (void)instance;
    (void)idle_rate;
    return true;
}

static void handle_keyboard_scan(uint32_t now_ms) {
    matrix_scan_raw(s_raw_matrix);
    bool deb_changed = matrix_debounce_step(s_raw_matrix, now_ms, &s_debounce);
    bool has_raw_activity = false;
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        if (s_raw_matrix[r] != 0U) {
            has_raw_activity = true;
            break;
        }
    }

    if (s_pwr.soft_locked) {
        if (keymap_check_unlock_combo(&s_nv_cfg, s_debounce.debounced)) {
            power_save_exit_soft_lock(&s_pwr, s_nv_cfg.ble_wake_ms, now_ms, &s_pwr_ops);
            s_swallow_until_release = true;
            s_pending_soft_lock = false;
        }
        return;
    }

    if (s_swallow_until_release) {
        if (!has_raw_activity && !matrix_any_debounced(&s_debounce) && !matrix_is_debouncing(&s_debounce)) {
            s_swallow_until_release = false;
            keymap_state_reset_keys(&s_keymap_st);
        }
        return;
    }

    if (has_raw_activity || deb_changed) {
        power_save_notify_activity(&s_pwr, now_ms);
    }

    keymap_output_t out;
    keymap_process_matrix(&s_nv_cfg, s_debounce.debounced, now_ms, &s_keymap_st, &out);

    if (out.req_soft_lock) {
        s_pending_soft_lock = true;
        s_pending_soft_lock_ms = now_ms + 400U;
        s_swallow_until_release = true;
        s_synth_stage = 0U;
        flush_empty_reports();
        return;
    }

    if (out.req_bootloader) {
        if (s_ee_reset_pending) {
            flash_store_erase_all();
            memcpy(&s_nv_cfg, &g_mtkb60ble_defaults, sizeof(s_nv_cfg));
            flash_store_save(&s_nv_cfg);
            s_ee_reset_pending = false;
            s_nv_dirty = false;
        } else if (s_nv_dirty) {
            flash_store_save(&s_nv_cfg);
            s_nv_dirty = false;
        }
        bootloader_jump_uf2();
    }
    if (out.req_ee_clear) {
        flash_store_erase_all();
        memcpy(&s_nv_cfg, &g_mtkb60ble_defaults, sizeof(s_nv_cfg));
        flash_store_save(&s_nv_cfg);
        s_ee_reset_pending = false;
        s_nv_dirty = false;
    }
    if (out.req_batt_query) {
        adc_batt_sample_hw(&s_batt);
        s_last_batt_ms = now_ms;
        if (!s_pwr.active_is_usb) {
            ble_bridge_send_battery(s_batt.pct);
            adc_batt_note_ble_tx(&s_batt, s_batt.pct);
            s_batt_sent_once = true;
        }
        /* ESC LED feedback: 1 long blink = battery OK, 5 fast blinks = LOW/CRIT */
        if (s_batt.pct >= BATT_LEVEL_OK) {
            led_blink_pattern(1U, 400U, 100U, now_ms);
        } else {
            led_blink_pattern(5U, 80U, 80U, now_ms);
        }
    }
    if (out.req_toggle_mode) {
        power_save_toggle_manual(&s_pwr, now_ms, &s_pwr_ops);
    }
    if (out.req_toggle_host) {
        s_nv_cfg.host_mode = (s_nv_cfg.host_mode == 0U) ? 1U : 0U;
        s_nv_dirty = true;
        s_nv_save_at_ms = now_ms + 30U;
        led_blink_pattern(s_nv_cfg.host_mode ? 2U : 1U, 120U, 120U, now_ms);
    }
    if (out.ble_cmd != 0U) {
        ble_bridge_send_cmd(out.ble_cmd);
    }

    if (s_pwr.active_is_usb) {
        if (out.kb_changed)       send_usb_keyboard(out.mods, out.keys);
        if (out.consumer_changed) send_usb_consumer(out.consumer_usage);
        if (out.system_changed)   send_usb_system(out.system_usage);
    } else {
        if (out.kb_changed) {
            ble_bridge_send_keyboard(out.mods, out.keys);
            for (uint8_t i = 0; i < 6U; i++) {
                if (out.keys[i] == 0x39U) { /* Caps Lock pressed in BLE: defense-in-depth UART grace window */
                    s_uart_rx_hold_until_ms = now_ms + CAPS_UART_GRACE_MS;
                    s_uart_rx_hold_active = true;
                    break;
                }
            }
        }
        if (out.consumer_changed) ble_bridge_send_consumer(out.consumer_usage);
        if (out.system_changed)   ble_bridge_send_system(out.system_usage);
    }
}

int main(void) {
    /* Plan C: verify the stamped image CRC before touching any peripheral. A partially written or
     * corrupted image goes straight back to PlumBootloader (unstamped SWD/ELF images are allowed). */
    if (image_check_verify((const uint8_t *)MTKB60BLE_APP_VTOR) == IMAGE_CHECK_BAD) {
        bootloader_jump_uf2();
    }

    gpio_clocks_init();

    clock_init_hsi_16mhz();
    bootmagic_check();

    /* Configure PC10 (USB VBUS detect) as INPUT_PULLDOWN */
    gpio_cfg(PIN_USB_VBUS_DET, GPIO_MODE_IN, GPIO_PULL_DOWN, GPIO_SPEED_LOW, 0U);

    /* Sweep PA7 (no RGB), PC9, PB0 (ADC1_IN8), and all unused pins to Analog mode */
    gpio_set_unused_analog();

    matrix_init();
    matrix_debounce_init(&s_debounce);
    keymap_state_init(&s_keymap_st);
    led_init();
    wk_pin_init();
    uart_ble_init(clock_get_apb2_hz());
    rtc_lpm_init();

    /* Explicit IRQ enable required after SystemInit() CPSID I across PlumBootloader handover */
    __enable_irq();

    flash_store_load(&s_nv_cfg, &g_mtkb60ble_defaults);
    adc_batt_init(&s_batt);
    adc_batt_sample_hw(&s_batt);

    bool vbus = gpio_read(PIN_USB_VBUS_DET);
    power_save_init(&s_pwr, vbus, millis(), &s_pwr_ops);
    if (s_pwr.active_is_usb) {
        /* nRF51822 (TNT-BT M V2) only goes to sleep on a WK_PIN HIGH->LOW edge [VERIFIED 2026-11-28]:
         * booting with WK already LOW left it advertising in USB mode (stock has the same bug).
         * Pulse WK HIGH briefly so the radio sleeps while USB is active. */
        wk_pin_set(true);
        delay_ms(NRF_WK_SLEEP_PULSE_MS);
        wk_pin_set(false);
    }
    s_last_scan_ms = millis();
    s_last_batt_ms = s_last_scan_ms;

    if (!s_pwr.active_is_usb) {
        ble_bridge_send_battery(s_batt.pct);
        adc_batt_note_ble_tx(&s_batt, s_batt.pct);
        s_batt_sent_once = true;
    }

    while (1) {
        if (s_usb_started) {
            tud_task();
            usb_shared_hid_pump();
            raw_hid_tx_pump();
        }

        uint32_t now = millis();
        if (!s_marked_healthy && now >= FAULT_GUARD_HEALTHY_MS) {
            fault_guard_mark_healthy(); /* plan D: a 10 s healthy run resets the consecutive-fault counter */
            s_marked_healthy = true;
        }
        if (s_uart_rx_hold_active && (int32_t)(now - s_uart_rx_hold_until_ms) >= 0) {
            s_uart_rx_hold_active = false;
        }
        if (s_ee_reset_pending && (int32_t)(now - s_ee_reset_at_ms) >= 0) {
            flash_store_erase_all();
            memcpy(&s_nv_cfg, &g_mtkb60ble_defaults, sizeof(s_nv_cfg));
            flash_store_save(&s_nv_cfg);
            s_ee_reset_pending = false;
            s_nv_dirty = false;
        }
        if (s_nv_dirty && (int32_t)(now - s_nv_save_at_ms) >= 0) {
            flash_store_save(&s_nv_cfg);
            s_nv_dirty = false;
        }
        if (s_boot_reboot_pending && (int32_t)(now - s_boot_reboot_at_ms) >= 0) {
            if (s_ee_reset_pending) {
                flash_store_erase_all();
                memcpy(&s_nv_cfg, &g_mtkb60ble_defaults, sizeof(s_nv_cfg));
                flash_store_save(&s_nv_cfg);
                s_ee_reset_pending = false;
                s_nv_dirty = false;
            } else if (s_nv_dirty) {
                flash_store_save(&s_nv_cfg);
                s_nv_dirty = false;
            }
            bootloader_jump_uf2();
        }

        if (!s_pwr.soft_locked) {
            synth_key_task(now);
        }

        /* Drain UART RX from nRF51822 for Caps Lock sync */
        (void)ble_bridge_poll_rx(&s_ble_caps);

        /* Periodic 60 s active BLE battery telemetry (never wakes STOP) */
        if (!s_pwr.active_is_usb && !s_pwr.soft_locked &&
            (uint32_t)(now - s_last_batt_ms) >= BATT_SAMPLE_PERIOD_MS) {
            s_last_batt_ms = now;
            adc_batt_sample_hw(&s_batt);
            if (!s_batt_sent_once || s_batt.pct != s_batt.last_ble_tx_pct) {
                ble_bridge_send_battery(s_batt.pct);
                adc_batt_note_ble_tx(&s_batt, s_batt.pct);
                s_batt_sent_once = true;
            }
        }

        /* Scan matrix at 1 kHz */
        if ((uint32_t)(now - s_last_scan_ms) >= 1U) {
            s_last_scan_ms = now;
            handle_keyboard_scan(now);
        }

        if (s_pending_soft_lock) {
            bool all_released = !matrix_any_debounced(&s_debounce) && !matrix_is_debouncing(&s_debounce);
            if (all_released || (int32_t)(now - s_pending_soft_lock_ms) >= 0) {
                s_pending_soft_lock = false;
                s_swallow_until_release = false;
                s_synth_stage = 0U;
                flush_empty_reports();
                keymap_state_reset_keys(&s_keymap_st);
                power_save_enter_soft_lock(&s_pwr, now, &s_pwr_ops);
            }
        }

        bool caps_now = s_pwr.active_is_usb ? s_usb_caps : s_ble_caps;
        bool sleeping = (s_pwr.state == PWR_STATE_BLE_LIGHT_STOP ||
                         s_pwr.state == PWR_STATE_BLE_DEEP_SLEEP ||
                         s_pwr.state == PWR_STATE_SOFT_LOCK);
        if (s_led_test_active && (int32_t)(now - s_led_test_until_ms) >= 0) {
            s_led_test_active = false;
        }
        if (s_led_test_active) {
            led_set_raw(s_led_test_mask);
        } else {
            led_update(s_pwr.active_is_usb, sleeping, caps_now, s_nv_cfg.led_flags, now);
        }

        bool vbus_now = gpio_read(PIN_USB_VBUS_DET);
        bool keep_awake = matrix_any_debounced(&s_debounce) ||
                          (s_synth_stage != 0U) ||
                          keymap_has_pending_tap(&s_keymap_st) ||
                          s_nv_dirty ||
                          s_ee_reset_pending ||
                          (s_raw_tx_count != 0U) ||
                          usb_shared_hid_pending() ||
                          s_uart_rx_hold_active ||
                          led_is_blinking() ||
                          s_led_test_active;
        bool woke = power_save_tick(&s_pwr,
                                    vbus_now,
                                    keep_awake,
                                    matrix_is_debouncing(&s_debounce),
                                    s_nv_cfg.light_stop_ms,
                                    s_nv_cfg.deep_sleep_sec,
                                    s_nv_cfg.ble_wake_ms,
                                    now,
                                    &s_pwr_ops);
        if (woke) {
            s_last_scan_ms = millis();
            handle_keyboard_scan(s_last_scan_ms);
        } else {
            __WFI();
        }
    }
}
