#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "board_mtkb60ble.h"
#include "hal/adc_batt.h"
#include "hal/fault_guard.h"
#include "hal/flash_store.h"
#include "hal/image_check.h"
#include "hal/rtc_lpm.h"
#include "keyboard/keymap.h"
#include "keyboard/led.h"
#include "keyboard/matrix.h"
#include "keyboard/power_save.h"
#include "protocol/ble_bridge.h"
#include "protocol/vial_hid.h"
#include "version.h"

/* --- Capture sink for BLE UART tests --- */
static uint8_t g_uart_log[128];
static size_t  g_uart_len = 0U;

static void test_uart_sink(const uint8_t *buf, size_t len) {
    assert(g_uart_len + len <= sizeof(g_uart_log));
    memcpy(&g_uart_log[g_uart_len], buf, len);
    g_uart_len += len;
}

/* --- Mock platform ops for Power FSM tests --- */
static uint32_t g_mock_now_ms = 0U;
static int      g_mock_clk_usb_calls = 0;
static int      g_mock_clk_ble_calls = 0;
static bool     g_mock_wk_pin = false;
static int      g_mock_leds_off_calls = 0;
static int      g_mock_wake_pulse_calls = 0;
static int      g_mock_lock_pulse_calls = 0;
static uint32_t g_mock_next_wake[8];
static uint32_t g_mock_wake_idx = 0U;
static bool     g_mock_stop_arm_rtc[8];
static bool     g_mock_stop_arm_uart[8];
static int      g_mock_stop_calls = 0;
static uint32_t g_mock_soft_wake[16];
static uint32_t g_mock_soft_wake_idx = 0U;
static uint16_t g_mock_soft_backoffs[16];
static bool     g_mock_unlock_seq[16];
static uint32_t g_mock_unlock_idx = 0U;
static int      g_mock_soft_stop_calls = 0;
static int      g_mock_batt_refresh_calls = 0;
static adc_batt_state_t g_mock_batt_st;

static void mock_clk_usb(void) { g_mock_clk_usb_calls++; }
static void mock_clk_ble(void) { g_mock_clk_ble_calls++; }
static void mock_set_wk(bool h) { g_mock_wk_pin = h; }
static void mock_delay(uint32_t ms) { g_mock_now_ms += ms; }
static void mock_leds_off(void) { g_mock_leds_off_calls++; }
static void mock_wake_pulse(uint32_t now) { (void)now; g_mock_wake_pulse_calls++; }
static void mock_lock_pulse(void) { g_mock_lock_pulse_calls++; }
static uint32_t mock_now(void) { return g_mock_now_ms; }

static void mock_refresh_batt(uint8_t mode) {
    (void)mode;
    g_mock_batt_refresh_calls++;
    adc_batt_apply_sample(&g_mock_batt_st, 1501U, 1501U);
}

static uint32_t mock_enter_stop(bool arm_rtc, uint16_t sec, bool arm_uart) {
    (void)sec;
    int idx = g_mock_stop_calls++;
    assert(idx < 8);
    g_mock_stop_arm_rtc[idx] = arm_rtc;
    g_mock_stop_arm_uart[idx] = arm_uart;
    return g_mock_next_wake[g_mock_wake_idx++];
}

static uint32_t mock_enter_soft_lock_stop(uint16_t stuck_backoff_sec) {
    assert(g_mock_soft_stop_calls < 16);
    g_mock_soft_backoffs[g_mock_soft_stop_calls++] = stuck_backoff_sec;
    return g_mock_soft_wake[g_mock_soft_wake_idx++];
}

static bool mock_check_unlock_combo(void) {
    assert(g_mock_unlock_idx < 16U);
    return g_mock_unlock_seq[g_mock_unlock_idx++];
}

static const power_save_ops_t g_mock_ops = {
    .set_clock_usb        = mock_clk_usb,
    .set_clock_ble        = mock_clk_ble,
    .set_wk_pin           = mock_set_wk,
    .delay_ms             = mock_delay,
    .leds_off             = mock_leds_off,
    .led_wake_pulse       = mock_wake_pulse,
    .led_lock_pulse       = mock_lock_pulse,
    .enter_stop           = mock_enter_stop,
    .enter_soft_lock_stop = mock_enter_soft_lock_stop,
    .check_unlock_combo   = mock_check_unlock_combo,
    .now_ms               = mock_now
};

static void test_debounce(void) {
    matrix_debounce_t db;
    matrix_debounce_init(&db);
    uint16_t raw[MATRIX_ROWS] = {0};

    raw[0] = 0x0001U;
    assert(!matrix_debounce_step(raw, 0U, &db));
    assert(db.debounced[0] == 0U && matrix_is_debouncing(&db));

    assert(!matrix_debounce_step(raw, 4U, &db));
    assert(matrix_debounce_step(raw, 5U, &db));
    assert(db.debounced[0] == 0x0001U && !matrix_is_debouncing(&db) && matrix_any_debounced(&db));

    raw[0] = 0U;
    assert(!matrix_debounce_step(raw, 10U, &db));
    assert(matrix_debounce_step(raw, 15U, &db));
    assert(db.debounced[0] == 0U && !matrix_any_debounced(&db));
    printf("PASS: test_debounce\n");
}

static void test_keymap_and_ble_frames(void) {
    mtkb60ble_nv_config_t cfg = g_mtkb60ble_defaults;
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS] = {0};

    assert(cfg.layout_options == 0x0008U);
    /* macOS bottom row order: LCTL, LGUI, LALT */
    assert(cfg.keymap[0][4][0] == 0x00E0U && cfg.keymap[0][4][1] == 0x00E3U && cfg.keymap[0][4][2] == 0x00E2U);
    assert(cfg.keymap[0][2][0] == 0x4139U); /* LT(1, KC_CAPS) */
    assert(cfg.keymap[0][4][9] == 0x5221U); /* Vial v6 MO(1), same as stock */
    assert(cfg.keymap[1][3][0] == KC_TRANSPARENT); /* stock RADIO_DFU removed */
    assert(KC_USER_BT_CH1 == 0x7E00U && KC_USER_BT_UNPAIR == 0x7E04U && KC_USER_SOFT_LOCK == 0x7E06U && KC_USER_BATT_Q == 0x7E07U); /* stock slot values */
    assert(cfg.keymap[1][2][13] == KC_TRANSPARENT); /* Fn+Enter QK_BOOT dropped per C6 */
    assert(cfg.keymap[1][3][11] == QK_BOOT && QK_BOOT == 0x7C00U); /* Vial v6, same as stock */

    keymap_state_init(&st);

    /* Press 'A' at r2,c1 */
    mat[2] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 10U, &st, &out);
    assert(out.kb_changed && out.keys[0] == 0x04U && out.mods == 0U);

    /* Release 'A' */
    mat[2] = 0U;
    keymap_process_matrix(&cfg, mat, 20U, &st, &out);
    assert(out.kb_changed && out.keys[0] == 0U);

    /* Hold MO(1) at r4,c9 + press 'R' (r1,c4) -> MODE_TOG */
    mat[4] = (1U << 9);
    keymap_process_matrix(&cfg, mat, 30U, &st, &out);
    assert(!out.req_toggle_mode);

    mat[1] = (1U << 4);
    keymap_process_matrix(&cfg, mat, 31U, &st, &out);
    assert(out.req_toggle_mode);

    /* Hold MO(1) + press 'I' (r1,c8) -> BT_CH1 (0x07) */
    mat[1] = (1U << 8);
    keymap_process_matrix(&cfg, mat, 35U, &st, &out);
    assert(out.ble_cmd == BLE_CMD_CH1);

    /* Fn+Enter (r2,c13) must NOT trigger bootloader (C6) */
    mat[1] = 0U;
    mat[2] = (1U << 13);
    keymap_process_matrix(&cfg, mat, 38U, &st, &out);
    assert(!out.req_bootloader);

    /* Fn+/ (r3,c11) triggers QK_BOOT (0x7C00) */
    mat[2] = 0U;
    mat[3] = (1U << 11);
    keymap_process_matrix(&cfg, mat, 40U, &st, &out);
    assert(out.req_bootloader);

    /* Fn+Z (r3,c2) triggers req_batt_query with NO 0x69 key leaked into HID report (C4) */
    mat[3] = (1U << 2);
    keymap_process_matrix(&cfg, mat, 45U, &st, &out);
    assert(out.req_batt_query && out.keys[0] == 0U);

    /* Stock RADIO_DFU slot (0x7E05) must never produce any BLE command / output */
    {
        mtkb60ble_nv_config_t c2;
        memcpy(&c2, &g_mtkb60ble_defaults, sizeof(c2));
        c2.keymap[0][1][1] = 0x7E05U;
        keymap_state_t s2;
        keymap_state_init(&s2);
        uint16_t m2[MATRIX_ROWS] = {0};
        m2[1] = (uint16_t)(1U << 1);
        keymap_output_t o2;
        keymap_process_matrix(&c2, m2, 1000U, &s2, &o2);
        assert(o2.ble_cmd == 0U && o2.keys[0] == 0U && !o2.req_bootloader && !o2.req_soft_lock);
    }

    /* Verify KC_USER_BT_PAIR is an unverified no-op */
    cfg.keymap[0][1][1] = KC_USER_BT_PAIR;
    memset(mat, 0, sizeof(mat));
    keymap_process_matrix(&cfg, mat, 50U, &st, &out);
    mat[1] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 55U, &st, &out);
    assert(!out.kb_changed && out.ble_cmd == 0U && !out.req_batt_query && !out.req_soft_lock);
    cfg = g_mtkb60ble_defaults;

    /* Verify exact BLE UART frames including FD 0D battery telemetry */
    ble_bridge_set_tx_sink(test_uart_sink);
    g_uart_len = 0U;
    uint8_t k6[6] = { 0x04U, 0U, 0U, 0U, 0U, 0U };
    ble_bridge_send_keyboard(0x02U, k6);
    static const uint8_t exp_kb[11] = { 0xFD, 0x00, 0x02, 0x00, 0x04, 0, 0, 0, 0, 0, 0xFF };
    assert(g_uart_len == 11U && memcmp(g_uart_log, exp_kb, 11U) == 0);

    g_uart_len = 0U;
    ble_bridge_send_cmd(BLE_CMD_CH1);
    static const uint8_t exp_cmd[11] = { 0xFD, 0x07, 1, 1, 1, 1, 1, 1, 1, 1, 0xFF };
    assert(g_uart_len == 11U && memcmp(g_uart_log, exp_cmd, 11U) == 0);

    g_uart_len = 0U;
    ble_bridge_send_battery(85U);
    static const uint8_t exp_bat[5] = { 0xFD, 0x0D, 85U, 0x00, 0xFF };
    assert(g_uart_len == 5U && memcmp(g_uart_log, exp_bat, 5U) == 0);

    /* LT(1, KC_CAPS) tap emits 0x39 briefly then releases */
    memset(mat, 0, sizeof(mat));
    keymap_state_init(&st);
    mat[2] = (1U << 0);
    keymap_process_matrix(&cfg, mat, 100U, &st, &out);
    assert(!out.kb_changed);
    mat[2] = 0U;
    keymap_process_matrix(&cfg, mat, 150U, &st, &out);
    assert(out.kb_changed && out.keys[0] == 0x39U);
    keymap_process_matrix(&cfg, mat, 170U, &st, &out);
    assert(out.kb_changed && out.keys[0] == 0x00U && !keymap_has_pending_tap(&st));

    printf("PASS: test_keymap_and_ble_frames\n");
}

static void test_adc_batt(void) {
    adc_batt_state_t st;
    adc_batt_init(&st);
    assert(st.pct == BATT_LEVEL_OK);

    /* 1. VDDA from VREFINT (cal 1501 @ 3300 mV) + guards */
    assert(adc_batt_calc_vdda_mv(1501U, 1501U) == 3300U);
    assert(adc_batt_calc_vdda_mv(0U, 1501U) == 3300U);
    assert(adc_batt_calc_vdda_mv(1501U, 0xFFFFU) == 3300U);
    assert(adc_batt_calc_vdda_mv(1598U, 1501U) >= 3095U && adc_batt_calc_vdda_mv(1598U, 1501U) <= 3105U);

    /* 2. Level mapping + hysteresis */
    assert(adc_batt_vdda_to_level(3300U, BATT_LEVEL_OK) == BATT_LEVEL_OK);
    assert(adc_batt_vdda_to_level(3249U, BATT_LEVEL_OK) == BATT_LEVEL_LOW);
    assert(adc_batt_vdda_to_level(3099U, BATT_LEVEL_OK) == BATT_LEVEL_CRIT);
    assert(adc_batt_vdda_to_level(3260U, BATT_LEVEL_LOW) == BATT_LEVEL_LOW);  /* < 3250 + 40 */
    assert(adc_batt_vdda_to_level(3295U, BATT_LEVEL_LOW) == BATT_LEVEL_OK);
    assert(adc_batt_vdda_to_level(3120U, BATT_LEVEL_CRIT) == BATT_LEVEL_CRIT); /* < 3100 + 40 */
    assert(adc_batt_vdda_to_level(3200U, BATT_LEVEL_CRIT) == BATT_LEVEL_LOW);

    /* 3. Normal 3.3 V: OK, PB0 fields zero */
    adc_batt_apply_sample(&st, 1501U, 1501U);
    assert(st.pct == BATT_LEVEL_OK && st.vdda_mv == 3300U && st.raw_adc == 0U && st.vbat_mv == 0U && st.sample_count == 1U);

    /* 4. LDO dropout to ~3200 mV (vref_raw 1548): LOW only after 3 consecutive samples */
    adc_batt_apply_sample(&st, 1548U, 1501U);
    assert(st.pct == BATT_LEVEL_OK && st.drop_streak == 1U);
    adc_batt_apply_sample(&st, 1501U, 1501U); /* single glitch resets */
    assert(st.pct == BATT_LEVEL_OK && st.drop_streak == 0U);
    adc_batt_apply_sample(&st, 1548U, 1501U);
    adc_batt_apply_sample(&st, 1548U, 1501U);
    assert(st.pct == BATT_LEVEL_OK);
    adc_batt_apply_sample(&st, 1548U, 1501U);
    assert(st.pct == BATT_LEVEL_LOW);

    /* 5. Further drop to ~3050 mV (vref_raw 1624): CRIT after 3 consecutive */
    adc_batt_apply_sample(&st, 1624U, 1501U);
    adc_batt_apply_sample(&st, 1624U, 1501U);
    assert(st.pct == BATT_LEVEL_LOW);
    adc_batt_apply_sample(&st, 1624U, 1501U);
    assert(st.pct == BATT_LEVEL_CRIT);

    /* 6. Charging (USB) brings VDDA back to 3.3 V: recovery immediate */
    adc_batt_apply_sample(&st, 1501U, 1501U);
    assert(st.pct == BATT_LEVEL_OK);

    printf("PASS: test_adc_batt\n");
}

static void test_lazy_sector3_erase(void) {
    flash_store_test_reset_backing();
    /* Inject stock QMK EEPROM/log signatures matching 0xC000 & 0xC800 offsets in CURRENT.UF2 */
    static const uint8_t qmk_sig[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    flash_store_test_write_raw_bytes(0x0000U, qmk_sig, 4U);
    flash_store_test_write_raw_bytes(0x0800U, qmk_sig, 4U);

    /* Read-only boot load MUST leave Sector 3 foreign bytes untouched (C2 + R2-4c) */
    mtkb60ble_nv_config_t cfg;
    flash_store_load(&cfg, &g_mtkb60ble_defaults);
    assert(cfg.magic == MTKB60BLE_NV_MAGIC && cfg.light_stop_ms == 50U);
    assert(flash_store_test_read_raw_byte(0x0800U) == 0xDEU);
    assert(flash_store_test_read_raw_byte(0x0000U) == 0xDEU);

    /* First save sees no valid MT60 slot + non-FF Sector 3 -> erases Sector 3 cleanly, writes slot 0 */
    cfg.light_stop_ms = 80U;
    assert(flash_store_save(&cfg));
    assert(flash_store_slot_count() == 1U);
    assert(flash_store_test_read_raw_byte(0x0800U) == 0xFFU);

    mtkb60ble_nv_config_t reloaded;
    flash_store_load(&reloaded, &g_mtkb60ble_defaults);
    assert(reloaded.light_stop_ms == 80U);
    printf("PASS: test_lazy_sector3_erase\n");
}

static void test_rtc_lpm_row_exti(void) {
    /* MTKB60BLE rows: PA1..PA5 -> EXTI1..EXTI5 (fixing DK6064 r3/r4 swap) */
    assert(rtc_lpm_row_mask_to_exti(1U << 0) == (1UL << 1));
    assert(rtc_lpm_row_mask_to_exti(1U << 1) == (1UL << 2));
    assert(rtc_lpm_row_mask_to_exti(1U << 2) == (1UL << 3));
    assert(rtc_lpm_row_mask_to_exti(1U << 3) == (1UL << 4));
    assert(rtc_lpm_row_mask_to_exti(1U << 4) == (1UL << 5));
    assert(rtc_lpm_row_mask_to_exti(0x1FU) == 0x3EUL);
    printf("PASS: test_rtc_lpm_row_exti\n");
}

static void test_led_nonblocking_pattern(void) {
    led_init();
    assert(!led_is_blinking());

    /* Non-blocking 3-blink pattern must drive PIN_LED_PRIMARY even while sleeping or in USB mode (R2-2) */
    led_blink_pattern(3U, 100U, 100U, 1000U);
    assert(led_is_blinking());

    /* Soft-Lock calls led_all_off() right after led_lock_pulse(); pattern must survive */
    led_all_off();
    assert(led_is_blinking());

    led_update(false, true, true, LED_FLAGS_DEFAULT, 1050U);
    assert(led_test_get_state(PIN_LED_PRIMARY) && !led_test_get_state(PIN_LED_MODE) && !led_test_get_state(PIN_LED_CAPS));

    led_update(true, false, true, LED_FLAGS_DEFAULT, 1150U);
    assert(!led_test_get_state(PIN_LED_PRIMARY) && led_is_blinking());

    led_update(true, false, false, LED_FLAGS_DEFAULT, 1250U);
    assert(led_test_get_state(PIN_LED_PRIMARY));

    led_update(true, false, false, LED_FLAGS_DEFAULT, 1600U);
    assert(!led_is_blinking());
    assert(led_test_get_state(PIN_LED_POWER) && led_test_get_state(PIN_LED_MODE));
    printf("PASS: test_led_nonblocking_pattern\n");
}

static void test_power_fsm_and_soft_lock(void) {
    power_save_ctx_t ctx;
    g_mock_now_ms = 0U;
    g_mock_clk_usb_calls = 0;
    g_mock_clk_ble_calls = 0;
    g_mock_stop_calls = 0;
    g_mock_wake_idx = 0U;

    power_save_init(&ctx, true, 0U, &g_mock_ops);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.active_is_usb);

    g_mock_now_ms = 1010U;
    assert(power_save_tick(&ctx, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && g_mock_wk_pin);

    g_mock_next_wake[0] = WAKE_SRC_RTC;
    g_mock_next_wake[1] = WAKE_SRC_KEY;
    g_mock_now_ms = 1060U;
    assert(power_save_tick(&ctx, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(ctx.stop_count == 1U && ctx.deep_sleep_count == 1U && g_mock_now_ms == 1080U);

    /* Soft-Lock unlock combo (Space + U) */
    mtkb60ble_nv_config_t cfg = g_mtkb60ble_defaults;
    uint16_t mat[MATRIX_ROWS] = {0};
    mat[4] = (1U << 7);
    mat[1] = (1U << 7);
    assert(keymap_check_unlock_combo(&cfg, mat));
    mat[2] = (1U << 6); /* H trap */
    assert(!keymap_check_unlock_combo(&cfg, mat));

    printf("PASS: test_power_fsm_and_soft_lock\n");
}

static void test_vial_hid_mtkb_extensions(void) {
    mtkb60ble_nv_config_t cfg = g_mtkb60ble_defaults;
    power_save_ctx_t pwr;
    power_save_init(&pwr, true, 100U, &g_mock_ops);
    adc_batt_init(&g_mock_batt_st);
    adc_batt_apply_sample(&g_mock_batt_st, 1501U, 1501U);
    adc_batt_note_ble_tx(&g_mock_batt_st, 100U);
    g_mock_batt_refresh_calls = 0;

    vial_telemetry_view_t view = {
        .uptime_ms = 5555U, .sysclk_mhz = 48U, .wk_pin = false,
        .ble_tx_frames = 3U, .uart_rx_total = 2U, .nv_slots_used = 1U,
        .live_matrix = NULL, .last_rx_bytes = { 0xFD, 0x01, 0x01, 0xFF }, .last_rx_count = 4U,
        .batt = &g_mock_batt_st, .refresh_batt = mock_refresh_batt
    };
    uint8_t rx[32] = {0}, tx[32] = {0};
    vial_actions_t act;

    /* Vial UID check: 6cd9a65ae8a37a8c */
    rx[0] = 0xFEU; rx[1] = 0x00U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    static const uint8_t exp_uid[8] = { 0x6CU, 0xD9U, 0xA6U, 0x5AU, 0xE8U, 0xA3U, 0x7AU, 0x8CU };
    assert(tx[0] == 6U && memcmp(&tx[4], exp_uid, 8U) == 0);

    /* 0xFD 0x04 blocks 0x0E (RADIO_DFU) and unknown commands */
    memset(rx, 0, 32U);
    rx[0] = 0xFDU; rx[1] = 0x04U; rx[2] = 0x0EU;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[2] == 0xFFU && !act.has_ble_cmd);

    rx[2] = BLE_CMD_CH2;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[2] == 0x00U && act.has_ble_cmd && act.ble_cmd == BLE_CMD_CH2);

    /* 0xFD 0x08 GET_BATTERY triggers refresh_batt when rx[2] != 0 and returns exact 17 B payload */
    memset(rx, 0, 32U);
    rx[0] = 0xFDU; rx[1] = 0x08U; rx[2] = 0x01U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(g_mock_batt_refresh_calls == 1);
    assert(tx[0] == 0xFDU && tx[1] == 0x08U && tx[2] == 0x00U);
    assert(tx[3] == g_mock_batt_st.pct);
    uint16_t rx_raw  = (uint16_t)tx[4]  | ((uint16_t)tx[5] << 8);
    uint16_t rx_vbat = (uint16_t)tx[6]  | ((uint16_t)tx[7] << 8);
    uint16_t rx_vdda = (uint16_t)tx[8]  | ((uint16_t)tx[9] << 8);
    uint16_t rx_vref = (uint16_t)tx[10] | ((uint16_t)tx[11] << 8);
    uint32_t rx_cnt  = (uint32_t)tx[12] | ((uint32_t)tx[13] << 8) | ((uint32_t)tx[14] << 16) | ((uint32_t)tx[15] << 24);
    assert(rx_raw == 0U && rx_vbat == 0U && rx_vdda == 3300U && tx[3] == BATT_LEVEL_OK);
    assert(rx_vref == 1501U && rx_cnt == 2U && tx[16] == 100U);
    for (uint8_t i = 17U; i < 32U; i++) {
        assert(tx[i] == 0U);
    }

    printf("PASS: test_vial_hid_mtkb_extensions\n");
}

static void test_host_mode_via13_and_v2_migration(void) {
    /* 1. NV v1 -> v2 migration preserves keymap/settings and sets host_mode=0 */
    flash_store_test_reset_backing();
    mtkb60ble_nv_config_t v1 = g_mtkb60ble_defaults;
    v1.version = 1U;
    v1.layout_options = 0x1234U;
    v1.light_stop_ms = 75U;
    v1.host_mode = 0x5AU; /* former reserved byte in v1 must be normalized to 0 */
    v1.keymap[0][0][0] = 0x0004U;
    v1.crc32 = flash_store_crc32((const uint8_t *)&v1, sizeof(v1) - sizeof(uint32_t));
    flash_store_test_write_raw_slot(0U, &v1);

    mtkb60ble_nv_config_t loaded;
    flash_store_load(&loaded, &g_mtkb60ble_defaults);
    assert(loaded.version == MTKB60BLE_NV_VERSION);
    assert(loaded.host_mode == 0U);
    assert(loaded.layout_options == 0x1234U && loaded.light_stop_ms == 75U);
    assert(loaded.keymap[0][0][0] == 0x0004U);

    /* 2. Persist host_mode=1 (VIA) and clamp invalid values */
    loaded.host_mode = 1U;
    assert(flash_store_save(&loaded));
    mtkb60ble_nv_config_t loaded2;
    flash_store_load(&loaded2, &g_mtkb60ble_defaults);
    assert(loaded2.version == MTKB60BLE_NV_VERSION && loaded2.host_mode == 1U);
    loaded2.host_mode = 99U;
    assert(flash_store_save(&loaded2));
    flash_store_load(&loaded, &g_mtkb60ble_defaults);
    assert(loaded.host_mode == 0U);

    /* 3. USER17 HOST_TOG, VIA 13 macOS consumer keycodes, and inert unsupported quantum keycodes */
    mtkb60ble_nv_config_t cfg = g_mtkb60ble_defaults;
    cfg.keymap[0][0][1] = KC_USER_HOST_TOG;
    assert(KC_USER_HOST_TOG == 0x7E11U);
    assert(keymap_consumer_usage(KC_MISSION_CTRL) == 0x029FU);
    assert(keymap_consumer_usage(KC_LAUNCHPAD) == 0x02A0U);
    keymap_state_t st;
    keymap_output_t out;
    keymap_state_init(&st);
    uint16_t mat[MATRIX_ROWS] = {0};
    mat[0] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 10U, &st, &out);
    assert(out.req_toggle_host);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 20U, &st, &out);

    /* Unsupported quantum keycodes (incl. low byte 0x2B = KC_TAB) must never leak raw HID keys */
    static const uint16_t inert_kcs[5] = { 0x7C2BU, 0x528BU, 0x52ABU, 0x7E3FU, 0x52CBU };
    for (size_t i = 0; i < 5U; i++) {
        keymap_state_init(&st);
        cfg.keymap[0][3][1] = inert_kcs[i];
        mat[3] = (1U << 1);
        keymap_process_matrix(&cfg, mat, 30U, &st, &out);
        assert(out.mods == 0U && out.keys[0] == 0U && out.consumer_usage == 0U && out.system_usage == 0U);
        mat[3] = 0U;
        keymap_process_matrix(&cfg, mat, 40U, &st, &out);
    }

    /* 4. VIA protocol 13 vs Vial protocol 9 + 0xFD 0x10/0x11 + 0x0E echo */
    power_save_ctx_t pwr;
    power_save_init(&pwr, true, 100U, &g_mock_ops);
    uint16_t live[MATRIX_ROWS] = { 0x0001U, 0x0002U, 0x0004U, 0x0008U, 0x0010U };
    vial_telemetry_view_t view = { .uptime_ms = 1234U, .sysclk_mhz = 48U, .live_matrix = live };
    uint8_t rx[32], tx[32];
    vial_actions_t act;

    /* Vial mode (host_mode=0) */
    cfg.host_mode = 0U;
    memset(rx, 0, 32U); rx[0] = 0x01U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0x01U && tx[1] == 0x00U && tx[2] == 0x09U);

    memset(rx, 0, 32U); rx[0] = 0x02U; rx[1] = 0x06U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, 32U); rx[0] = 0x02U; rx[1] = 0x03U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0x02U && tx[1] == 0x03U && tx[2] == 0x00U && tx[3] == 0x01U && tx[10] == 0x00U && tx[11] == 0x10U);

    /* Switch to VIA mode via 0xFD 0x11 */
    memset(rx, 0, 32U); rx[0] = 0xFDU; rx[1] = 0x11U; rx[2] = 0x02U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[2] == 0xFFU && cfg.host_mode == 0U);

    memset(rx, 0, 32U); rx[0] = 0xFDU; rx[1] = 0x11U; rx[2] = 0x01U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[2] == 0x00U && tx[3] == 0x01U && cfg.host_mode == 1U && act.req_save_nv && act.has_host_mode_cmd && act.host_mode == 1U);

    /* VIA mode (host_mode=1) */
    memset(rx, 0, 32U); rx[0] = 0x01U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0x01U && tx[1] == 0x00U && tx[2] == 0x0DU);

    memset(rx, 0, 32U); rx[0] = 0x02U; rx[1] = 0x04U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    uint32_t fw_u32 = ((uint32_t)tx[2] << 24) | ((uint32_t)tx[3] << 16) | ((uint32_t)tx[4] << 8) | tx[5];
    assert(tx[0] == 0x02U && tx[1] == 0x04U && fw_u32 == FW_VERSION_U32);

    memset(rx, 0, 32U); rx[0] = 0x02U; rx[1] = 0x06U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0x02U && tx[1] == 0x06U && tx[2] == 0x00U && tx[3] == 0x00U && tx[4] == 0x00U && tx[5] == 0x08U);

    memset(rx, 0, 32U); rx[0] = 0x02U; rx[1] = 0x03U; rx[2] = 0x02U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0x02U && tx[1] == 0x03U && tx[2] == 0x02U && tx[3] == 0x00U && tx[4] == 0x04U && tx[7] == 0x00U && tx[8] == 0x10U);

    memset(rx, 0, 32U); rx[0] = 0x03U; rx[1] = 0x05U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0x03U && tx[1] == 0x05U && act.req_identify);

    /* 0x0E MACRO_GET_BUFFER preserves offset/size echo */
    memset(rx, 0, 32U); rx[0] = 0x0EU; rx[1] = 0x00U; rx[2] = 0x1CU; rx[3] = 0x1CU; rx[4] = 0xAAU;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0x0EU && tx[1] == 0x00U && tx[2] == 0x1CU && tx[3] == 0x1CU && tx[4] == 0x00U);

    /* 0xFD 0x10 Firmware version & identity */
    memset(rx, 0, 32U); rx[0] = 0xFDU; rx[1] = 0x10U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[1] == 0x10U && tx[2] == 0x00U);
    assert(tx[3] == FW_VERSION_MAJOR && tx[4] == FW_VERSION_MINOR && tx[5] == FW_VERSION_PATCH);
    assert(tx[6] == MTKB60BLE_NV_VERSION && tx[7] == 6U && tx[8] == 1U);
    assert(tx[14] == 'c' && tx[15] == 'f' && tx[16] == 'w');
    assert(MTKB60BLE_USB_BCD == FW_USB_BCD && (MTKB60BLE_USB_BCD & 0xF000U) == 0x9000U);

    printf("PASS: test_host_mode_via13_and_v2_migration\n");
}

static uint8_t s_img[0x10000];

static void test_image_check(const char *sample_path) {
    /* CRC-32/MPEG-2 check value */
    assert(image_crc32_mpeg2(0xFFFFFFFFUL, (const uint8_t *)"123456789", 9U) == 0x0376E6E7UL);

    /* Unstamped (SWD/ELF) image: check skipped */
    memset(s_img, 0xA5, 0x400);
    memset(&s_img[0x1C], 0, 8);
    assert(image_check_verify(s_img) == IMAGE_CHECK_UNSTAMPED);

    /* Python-stamped sample must verify; any flipped byte or truncated length must fail */
    FILE *f = fopen(sample_path, "rb");
    assert(f != NULL);
    size_t n = fread(s_img, 1, sizeof(s_img), f);
    fclose(f);
    assert(n == 4100U);
    assert(image_check_verify(s_img) == IMAGE_CHECK_OK);
    s_img[2000] ^= 0x01U;
    assert(image_check_verify(s_img) == IMAGE_CHECK_BAD);
    s_img[2000] ^= 0x01U;
    s_img[0x1C] ^= 0x80U; /* wrong stored CRC */
    assert(image_check_verify(s_img) == IMAGE_CHECK_BAD);
    s_img[0x1C] ^= 0x80U;
    assert(image_check_verify(s_img) == IMAGE_CHECK_OK);

    /* Partial copy: stamp says 4100 B but tail is still erased flash */
    memset(&s_img[3000], 0xFF, 1100);
    assert(image_check_verify(s_img) == IMAGE_CHECK_BAD);

    /* Length guards */
    s_img[0x20] = 0x02U; s_img[0x21] = 0x00U; s_img[0x22] = 0x01U; s_img[0x23] = 0x00U; /* 0x10002 */
    assert(image_check_verify(s_img) == IMAGE_CHECK_BAD);
    printf("PASS: test_image_check\n");
}

static void test_fault_guard(void) {
    bool bl = true;
    /* Garbage / reset backup register -> first fault counts 1 */
    uint32_t r = fault_guard_step(0x12345678UL, &bl);
    assert(!bl && fault_guard_count(r) == 1U);
    r = fault_guard_step(r, &bl);
    assert(!bl && fault_guard_count(r) == 2U);
    /* Third consecutive fault -> PlumBootloader, counter restarts */
    r = fault_guard_step(r, &bl);
    assert(bl && fault_guard_count(r) == 0U && (r & FAULT_GUARD_MAGIC_MASK) == FAULT_GUARD_MAGIC);
    r = fault_guard_step(r, &bl);
    assert(!bl && fault_guard_count(r) == 1U);
    assert(fault_guard_count(0U) == 0U);
    printf("PASS: test_fault_guard\n");
}

int main(int argc, char **argv) {
    assert(argc >= 2);
    assert(sizeof(mtkb60ble_nv_config_t) % 4U == 0U);
    test_image_check(argv[1]);
    test_fault_guard();
    test_debounce();
    test_keymap_and_ble_frames();
    test_adc_batt();
    test_lazy_sector3_erase();
    test_rtc_lpm_row_exti();
    test_led_nonblocking_pattern();
    test_power_fsm_and_soft_lock();
    test_vial_hid_mtkb_extensions();
    test_host_mode_via13_and_v2_migration();
    printf("ALL MTKB60BLE HOST UNIT TESTS PASSED\n");
    return 0;
}
