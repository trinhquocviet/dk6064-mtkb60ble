#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "board_dk6064.h"
#include "hal/flash_store.h"
#include "hal/rtc_lpm.h"
#include "keyboard/keymap.h"
#include "keyboard/led.h"
#include "keyboard/matrix.h"
#include "keyboard/power_save.h"
#include "protocol/ble_bridge.h"
#include "protocol/vial_hid.h"
#include "version.h"
#include "golden_v5_v6.h"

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

static void mock_clk_usb(void) { g_mock_clk_usb_calls++; }
static void mock_clk_ble(void) { g_mock_clk_ble_calls++; }
static void mock_set_wk(bool h) { g_mock_wk_pin = h; }
static void mock_delay(uint32_t ms) { g_mock_now_ms += ms; }
static void mock_leds_off(void) { g_mock_leds_off_calls++; }
static void mock_wake_pulse(uint32_t now) { (void)now; g_mock_wake_pulse_calls++; }
static void mock_lock_pulse(void) { g_mock_lock_pulse_calls++; }
static uint32_t mock_now(void) { return g_mock_now_ms; }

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

    /* Press bounces at t=0 -> not committed until t=5 */
    raw[0] = 0x0001U;
    assert(!matrix_debounce_step(raw, 0U, &db));
    assert(db.debounced[0] == 0U);
    assert(matrix_is_debouncing(&db));

    assert(!matrix_debounce_step(raw, 4U, &db));
    assert(db.debounced[0] == 0U);

    assert(matrix_debounce_step(raw, 5U, &db));
    assert(db.debounced[0] == 0x0001U);
    assert(!matrix_is_debouncing(&db));
    assert(matrix_any_debounced(&db));

    /* Release bounces at t=10 -> committed at t=15 */
    raw[0] = 0U;
    assert(!matrix_debounce_step(raw, 10U, &db));
    assert(matrix_debounce_step(raw, 15U, &db));
    assert(db.debounced[0] == 0U);
    assert(!matrix_any_debounced(&db));
    printf("PASS: test_debounce\n");
}

static void test_keymap_and_ble_frames(void) {
    dk6064_nv_config_t cfg = g_dk6064_defaults;
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS] = {0};

    keymap_state_init(&st);

    /* Press 'A' at r2,c1 */
    mat[2] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 10U, &st, &out);
    assert(out.kb_changed && out.keys[0] == 0x04U && out.mods == 0U);

    /* Release 'A' */
    mat[2] = 0U;
    keymap_process_matrix(&cfg, mat, 20U, &st, &out);
    assert(out.kb_changed && out.keys[0] == 0U);

    /* Hold MO(1) at r4,c10 + press 'R' (r1,c4) -> Fn+R = USER04 (MODE_TOG) -> mode toggle */
    mat[4] = (1U << 10);
    keymap_process_matrix(&cfg, mat, 30U, &st, &out);
    assert(!out.req_toggle_mode);

    mat[1] = (1U << 4);
    keymap_process_matrix(&cfg, mat, 31U, &st, &out);
    assert(out.req_toggle_mode);

    /* While MO(1) held, press 'I' (r1,c8) -> USER00 (BT_CH1) -> BLE_CMD_CH1 (0x07) */
    mat[1] = (1U << 8);
    keymap_process_matrix(&cfg, mat, 35U, &st, &out);
    assert(out.ble_cmd == BLE_CMD_CH1);

    /* Verify exact UART frames */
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
    ble_bridge_send_consumer(0x00E9U);
    static const uint8_t exp_cons[5] = { 0xFD, 0x0B, 0xE9, 0x00, 0xFF };
    assert(g_uart_len == 5U && memcmp(g_uart_log, exp_cons, 5U) == 0);

    /* Verify Fn+Enter (r2,c13) on Layer 1 -> req_bootloader */
    mat[1] = 0U;
    mat[2] = (1U << 13);
    keymap_process_matrix(&cfg, mat, 40U, &st, &out);
    assert(out.req_bootloader);

    /* Release all keys cleanly */
    memset(mat, 0, sizeof(mat));
    keymap_process_matrix(&cfg, mat, 50U, &st, &out);

    /* Test LT(1, KC_A) at r3,c1: tap emits KC_A for TAP_HOLD_MS then releases */
    cfg.keymap[0][3][1] = 0x4104U; /* LT(1, KC_A) */
    mat[3] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 100U, &st, &out);
    assert(!out.kb_changed);
    mat[3] = 0U;
    keymap_process_matrix(&cfg, mat, 150U, &st, &out); /* held 50ms < 200ms -> tap latched until 165 */
    assert(out.kb_changed && out.keys[0] == 0x04U);
    keymap_process_matrix(&cfg, mat, 160U, &st, &out); /* still within 15ms hold */
    assert(!out.kb_changed && keymap_has_pending_tap(&st));
    keymap_process_matrix(&cfg, mat, 165U, &st, &out); /* expired -> releases KC_A */
    assert(out.kb_changed && out.keys[0] == 0x00U && !keymap_has_pending_tap(&st));

    /* Test MT(MOD_LCTL, KC_A) hold >= TAPPING_TERM_MS asserts LCTRL without tapping KC_A */
    cfg.keymap[0][3][1] = 0x2104U; /* v6 MT(MOD_LCTL=1, KC_A) */
    mat[3] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 200U, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 410U, &st, &out); /* >= 200ms -> MOD_LCTL active */
    assert(out.kb_changed && out.mods == 0x01U && out.keys[0] == 0U);
    mat[3] = 0U;
    keymap_process_matrix(&cfg, mat, 420U, &st, &out);
    assert(out.kb_changed && out.mods == 0x00U && out.keys[0] == 0U);

    printf("PASS: test_keymap_and_ble_frames\n");
}

static void test_power_fsm(void) {
    power_save_ctx_t ctx;
    g_mock_now_ms = 0U;
    g_mock_clk_usb_calls = 0;
    g_mock_clk_ble_calls = 0;
    g_mock_stop_calls = 0;
    g_mock_wake_idx = 0U;

    /* Boot on USB */
    power_save_init(&ctx, true, 0U, &g_mock_ops);
    assert(ctx.state == PWR_STATE_USB_ACTIVE);
    assert(ctx.active_is_usb && !g_mock_wk_pin);
    assert(g_mock_clk_usb_calls == 1);

    /* Never STOP while USB is plugged */
    g_mock_now_ms = 1000U;
    assert(!power_save_tick(&ctx, true, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(g_mock_stop_calls == 0);

    /* Unplug USB -> BLE_ACTIVE at 16 MHz HSI, WK_PIN HIGH */
    g_mock_now_ms = 1010U;
    assert(power_save_tick(&ctx, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(ctx.state == PWR_STATE_BLE_ACTIVE);
    assert(!ctx.active_is_usb && g_mock_wk_pin);
    assert(g_mock_clk_ble_calls == 1);

    /* Idle for 40 ms (< 50 ms) -> stays awake */
    g_mock_now_ms = 1050U;
    assert(!power_save_tick(&ctx, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(g_mock_stop_calls == 0);

    /* Idle for 50 ms -> Light STOP -> RTC expires -> Deep Sleep (WK_PIN LOW) -> Key wake -> WK_PIN HIGH */
    g_mock_next_wake[0] = WAKE_SRC_RTC;
    g_mock_next_wake[1] = WAKE_SRC_KEY;
    g_mock_now_ms = 1060U;
    assert(power_save_tick(&ctx, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(g_mock_stop_calls == 2);
    assert(g_mock_stop_arm_rtc[0] && g_mock_stop_arm_uart[0]);
    assert(!g_mock_stop_arm_rtc[1] && !g_mock_stop_arm_uart[1]);
    assert(ctx.stop_count == 1U && ctx.deep_sleep_count == 1U);
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && g_mock_wk_pin);
    assert(g_mock_now_ms == 1080U); /* 20 ms ble_wake_ms applied */

    printf("PASS: test_power_fsm\n");
}

static void test_flash_and_vial(void) {
    flash_store_test_reset_backing();
    dk6064_nv_config_t cfg;
    flash_store_load(&cfg, &g_dk6064_defaults);
    assert(cfg.light_stop_ms == 50U);
    assert(flash_store_slot_count() == 0U);

    cfg.light_stop_ms = 75U;
    assert(flash_store_save(&cfg));
    assert(flash_store_slot_count() == 1U);

    dk6064_nv_config_t reloaded;
    flash_store_load(&reloaded, &g_dk6064_defaults);
    assert(reloaded.light_stop_ms == 75U);

    /* Vial UID & Bootloader jump & Vendor Telemetry */
    power_save_ctx_t pwr;
    power_save_init(&pwr, true, 100U, &g_mock_ops);
    vial_telemetry_view_t view = {
        .uptime_ms = 1234U, .sysclk_mhz = 48U, .wk_pin = false,
        .ble_tx_frames = 9U, .uart_rx_total = 4U, .nv_slots_used = 1U,
        .live_matrix = NULL, .last_rx_bytes = { 1, 1 }, .last_rx_count = 2U
    };
    uint8_t rx[32] = {0}, tx[32] = {0};
    vial_actions_t act;

    /* 0xFE 0x00 -> VIAL_GET_KEYBOARD_ID */
    rx[0] = 0xFEU; rx[1] = 0x00U;
    vial_hid_process_packet(rx, tx, &reloaded, &pwr, &view, &act);
    static const uint8_t exp_uid[8] = { 0xDC, 0xAB, 0xBA, 0xF3, 0x1D, 0x30, 0x01, 0x8F };
    assert(tx[0] == 6U && memcmp(&tx[4], exp_uid, 8U) == 0);

    /* 0x0B -> VIA BOOTLOADER_JUMP */
    memset(rx, 0, 32U);
    rx[0] = 0x0BU;
    vial_hid_process_packet(rx, tx, &reloaded, &pwr, &view, &act);
    assert(act.req_bootloader);

    /* 0xFD 0x01 -> Telemetry */
    memset(rx, 0, 32U);
    rx[0] = 0xFDU; rx[1] = 0x01U;
    vial_hid_process_packet(rx, tx, &reloaded, &pwr, &view, &act);
    assert(tx[2] == 1U && tx[8] == 48U);

    /* Partial 0x13 DYNAMIC_KEYMAP_SET_BUFFER -> deferred NV save + 0x12 readback */
    memset(rx, 0, 32U);
    rx[0] = 0x13U;
    rx[1] = 0x00U; rx[2] = 0x00U; /* offset 0 */
    rx[3] = 0x04U;                /* 4 bytes = 2 keycodes */
    rx[4] = 0x00U; rx[5] = 0x05U; /* KC_B (BE) */
    rx[6] = 0x00U; rx[7] = 0x06U; /* KC_C (BE) */
    vial_hid_process_packet(rx, tx, &reloaded, &pwr, &view, &act);
    assert(act.req_save_nv_deferred && !act.req_save_nv);

    memset(rx, 0, 32U);
    rx[0] = 0x12U; rx[1] = 0x00U; rx[2] = 0x00U; rx[3] = 0x04U;
    vial_hid_process_packet(rx, tx, &reloaded, &pwr, &view, &act);
    assert(tx[4] == 0x00U && tx[5] == 0x05U && tx[6] == 0x00U && tx[7] == 0x06U);

    /* 0xFD 0x03 Set & persist power config */
    memset(rx, 0, 32U);
    rx[0] = 0xFDU; rx[1] = 0x03U;
    rx[2] = 60U; rx[3] = 0U;   /* light_stop_ms = 60 */
    rx[4] = 0x2CU; rx[5] = 1U; /* deep_sleep_sec = 300 */
    rx[6] = 25U; rx[7] = 0U;   /* ble_wake_ms = 25 */
    rx[8] = 0x05U;             /* led_flags = 0x05 */
    vial_hid_process_packet(rx, tx, &reloaded, &pwr, &view, &act);
    assert(act.req_save_nv && reloaded.light_stop_ms == 60U && reloaded.ble_wake_ms == 25U && reloaded.led_flags == 0x05U);

    printf("PASS: test_flash_and_vial\n");
}

static void test_soft_lock(void) {
    dk6064_nv_config_t cfg = g_dk6064_defaults;
    uint16_t mat[MATRIX_ROWS] = {0};

    /* 1. Unlock combo validation (Space + U, no H/J traps, <= 3 keys) */
    mat[1] = (1U << 7); /* U alone */
    assert(!keymap_check_unlock_combo(&cfg, mat));

    memset(mat, 0, sizeof(mat));
    mat[4] = (1U << 7); /* Space alone */
    assert(!keymap_check_unlock_combo(&cfg, mat));

    mat[1] = (1U << 7); /* Space (r4,c7) + U (r1,c7) */
    assert(keymap_check_unlock_combo(&cfg, mat));

    mat[4] = (1U << 4); /* Split-space (r4,c4) + U (r1,c7) */
    assert(keymap_check_unlock_combo(&cfg, mat));

    mat[2] = (1U << 6); /* + H trap */
    assert(!keymap_check_unlock_combo(&cfg, mat));

    mat[2] = (1U << 7); /* + J trap */
    assert(!keymap_check_unlock_combo(&cfg, mat));

    mat[2] = 0U;
    mat[0] = (1U << 1) | (1U << 2); /* 4 keys pressed total */
    assert(!keymap_check_unlock_combo(&cfg, mat));

    /* 2. Selective wake masks */
    uint8_t rm = 0U;
    uint16_t cm = 0U;
    keymap_get_unlock_wake_masks(&cfg, &rm, &cm);
    assert(rm == (1U << 1) && cm == (1U << 7));

    dk6064_nv_config_t no_u = cfg;
    no_u.keymap[0][1][7] = KC_NO;
    keymap_get_unlock_wake_masks(&no_u, &rm, &cm);
    assert(rm == (1U << 1) && cm == (1U << 7)); /* fallback */

    /* 3. Hold Fn (r4,c10) then press CapsLock (r2,c0) -> triggers req_soft_lock without emitting a key */
    keymap_state_t st;
    keymap_output_t out;
    keymap_state_init(&st);
    memset(mat, 0, sizeof(mat));
    mat[4] = (1U << 10); /* Fn */
    keymap_process_matrix(&cfg, mat, 95U, &st, &out);
    assert(!out.req_soft_lock);
    mat[2] = (1U << 0);  /* + CapsLock -> Layer 1 USER05 (SOFT_LOCK) */
    keymap_process_matrix(&cfg, mat, 100U, &st, &out);
    assert(out.req_soft_lock && out.keys[0] == 0U);

    /* 4. Battery Soft-Lock FSM: false wake re-sleeps -> Space+U unlocks -> USB plug auto-unlocks */
    power_save_ctx_t pwr;
    g_mock_now_ms = 0U;
    g_mock_clk_usb_calls = 0;
    g_mock_clk_ble_calls = 0;
    g_mock_soft_stop_calls = 0;
    g_mock_soft_wake_idx = 0U;
    g_mock_unlock_idx = 0U;
    g_mock_lock_pulse_calls = 0;

    power_save_init(&pwr, false, 0U, &g_mock_ops);
    assert(pwr.state == PWR_STATE_BLE_ACTIVE && g_mock_wk_pin);

    g_mock_now_ms = 10U;
    power_save_enter_soft_lock(&pwr, g_mock_now_ms, &g_mock_ops);
    assert(pwr.soft_locked && pwr.state == PWR_STATE_SOFT_LOCK);
    assert(!g_mock_wk_pin && g_mock_lock_pulse_calls == 1 && pwr.soft_lock_count == 1U);

    /* Stays out of STOP while Fn+CapsLock release debouncing */
    g_mock_now_ms = 15U;
    assert(!power_save_tick(&pwr, false, true, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(g_mock_soft_stop_calls == 0);

    /* False key wake (fail combo) -> loops in STOP -> Space+U succeeds */
    g_mock_soft_wake[0] = WAKE_SRC_KEY;
    g_mock_soft_wake[1] = WAKE_SRC_KEY;
    g_mock_unlock_seq[0] = false;
    g_mock_unlock_seq[1] = true;
    g_mock_now_ms = 20U;
    assert(power_save_tick(&pwr, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(g_mock_soft_stop_calls == 2);
    assert(!pwr.soft_locked && pwr.state == PWR_STATE_BLE_ACTIVE && g_mock_wk_pin);
    assert(g_mock_now_ms == 40U); /* 20ms ble_wake_ms applied */

    /* Second lock -> USB cable wake auto-unlocks */
    g_mock_now_ms = 50U;
    power_save_enter_soft_lock(&pwr, g_mock_now_ms, &g_mock_ops);
    g_mock_soft_wake[2] = WAKE_SRC_USB;
    g_mock_now_ms = 60U;
    assert(power_save_tick(&pwr, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(g_mock_soft_stop_calls == 3);
    assert(!pwr.soft_locked && pwr.state == PWR_STATE_USB_ACTIVE && !g_mock_wk_pin);

    /* 5. USB desk lock: stays in SOFT_LOCK while plugged, transitions to battery STOP on unplug */
    g_mock_now_ms = 70U;
    power_save_enter_soft_lock(&pwr, g_mock_now_ms, &g_mock_ops);
    assert(pwr.soft_locked && pwr.usb_vbus_present);
    g_mock_now_ms = 80U;
    assert(!power_save_tick(&pwr, true, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(pwr.soft_locked && g_mock_soft_stop_calls == 3);

    g_mock_soft_wake[3] = WAKE_SRC_KEY;
    g_mock_unlock_seq[2] = true;
    g_mock_now_ms = 90U;
    assert(power_save_tick(&pwr, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(g_mock_soft_stop_calls == 4 && !pwr.soft_locked && pwr.state == PWR_STATE_BLE_ACTIVE);

    /* 6. Vendor HID 0xFD 0x07 lock/unlock + telemetry state=4 */
    uint8_t rx[32] = {0}, tx[32] = {0};
    vial_actions_t act;
    vial_telemetry_view_t view = {
        .uptime_ms = 500U, .sysclk_mhz = 48U, .wk_pin = false,
        .ble_tx_frames = 0U, .uart_rx_total = 0U, .nv_slots_used = 1U,
        .live_matrix = NULL, .last_rx_count = 0U
    };
    rx[0] = 0xFDU; rx[1] = 0x07U; rx[2] = 0x01U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(act.has_soft_lock_cmd && act.soft_lock_enable && tx[2] == 0x00U && tx[3] == 0x01U);

    pwr.state = PWR_STATE_SOFT_LOCK;
    memset(rx, 0, 32U);
    rx[0] = 0xFDU; rx[1] = 0x01U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[3] == (uint8_t)PWR_STATE_SOFT_LOCK);

    /* 7. NV v1 -> v3 migration preserves custom settings & migrates Fn+CapsLock to SOFT_LOCK */
    flash_store_test_reset_backing();
    dk6064_nv_config_t v1 = g_dk6064_defaults;
    v1.version = 1U;
    v1.light_stop_ms = 75U;
    v1.keymap[1][2][0] = 0x0039U; /* old v1 default KC_CAPS */
    v1.crc32 = flash_store_crc32((const uint8_t *)&v1, sizeof(v1) - sizeof(uint32_t));
    flash_store_test_write_raw_slot(0U, &v1);
    dk6064_nv_config_t loaded;
    flash_store_load(&loaded, &g_dk6064_defaults);
    assert(loaded.version == DK6064_NV_VERSION);
    assert(loaded.light_stop_ms == 75U);
    assert(loaded.keymap[1][2][0] == KC_USER_SOFT_LOCK);

    /* 8. A2 RTC bag-press exponential backoff + key gating, and A7 spurious wake telemetry */
    g_mock_soft_stop_calls = 0;
    g_mock_soft_wake_idx = 0U;
    g_mock_unlock_idx = 0U;
    g_mock_now_ms = 100U;
    power_save_init(&pwr, false, g_mock_now_ms, &g_mock_ops);
    power_save_enter_soft_lock(&pwr, g_mock_now_ms, &g_mock_ops);
    g_mock_soft_wake[0] = WAKE_SRC_RTC;
    g_mock_soft_wake[1] = WAKE_SRC_RTC;
    g_mock_soft_wake[2] = WAKE_SRC_RTC;
    g_mock_soft_wake[3] = WAKE_SRC_RTC;
    g_mock_soft_wake[4] = WAKE_SRC_RTC;
    g_mock_soft_wake[5] = WAKE_SRC_KEY; /* false key wake resets backoff to 2 s */
    g_mock_soft_wake[6] = WAKE_SRC_RTC;
    g_mock_soft_wake[7] = WAKE_SRC_KEY; /* Space+U succeeds */
    g_mock_unlock_seq[0] = false;
    g_mock_unlock_seq[1] = true;
    assert(power_save_tick(&pwr, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(g_mock_soft_stop_calls == 8);
    assert(g_mock_soft_backoffs[0] == 2U);
    assert(g_mock_soft_backoffs[1] == 4U);
    assert(g_mock_soft_backoffs[2] == 8U);
    assert(g_mock_soft_backoffs[3] == 16U);
    assert(g_mock_soft_backoffs[4] == 30U);
    assert(g_mock_soft_backoffs[5] == 30U);
    assert(g_mock_soft_backoffs[6] == 2U);
    assert(g_mock_soft_backoffs[7] == 4U);
    assert(g_mock_unlock_idx == 2U); /* only KEY wakes invoke check_unlock_combo */
    assert(!pwr.soft_locked && pwr.state == PWR_STATE_BLE_ACTIVE);

    /* Spurious wake (WAKE_SRC_NONE) in normal STOP & soft-lock STOP + 0xFD 0x06 counters */
    g_mock_stop_calls = 0;
    g_mock_wake_idx = 0U;
    g_mock_next_wake[0] = WAKE_SRC_NONE;
    g_mock_now_ms = 1000U;
    assert(power_save_tick(&pwr, false, false, false, 50U, 300U, 20U, g_mock_now_ms, &g_mock_ops));
    assert(pwr.spurious_wake_count == 1U);

    power_save_enter_soft_lock(&pwr, 1010U, &g_mock_ops);
    g_mock_soft_stop_calls = 0;
    g_mock_soft_wake_idx = 0U;
    g_mock_soft_wake[0] = WAKE_SRC_NONE;
    assert(!power_save_tick(&pwr, false, false, false, 50U, 300U, 20U, 1020U, &g_mock_ops));
    assert(g_mock_soft_stop_calls == 1 && pwr.soft_locked && pwr.spurious_wake_count == 2U);

    memset(rx, 0, 32U);
    memset(tx, 0, 32U);
    rx[0] = 0xFDU; rx[1] = 0x06U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    uint32_t tx_spurious = (uint32_t)tx[24] | ((uint32_t)tx[25] << 8) | ((uint32_t)tx[26] << 16) | ((uint32_t)tx[27] << 24);
    uint32_t tx_softlocks = (uint32_t)tx[28] | ((uint32_t)tx[29] << 8) | ((uint32_t)tx[30] << 16) | ((uint32_t)tx[31] << 24);
    assert(tx_spurious == 2U && tx_softlocks == 2U);

    printf("PASS: test_soft_lock\n");
}

static void test_v3_keycodes_and_macos(void) {
    dk6064_nv_config_t cfg = g_dk6064_defaults;
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS] = {0};

    /* Range constants (v6): custom range disjoint from every quantum range */
    assert(QK_CLEAR_EEPROM == 0x7C03U && QK_BOOT == 0x7C00U);
    assert(KC_USER(0) == 0x7E00U && KC_USER_BATT_Q == 0x7E08U && KC_USER_MAC_SHOT == 0x7E0FU);
    assert(QK_MODS_MAX < QK_MOD_TAP_MIN && QK_MOD_TAP_MAX < QK_LAYER_TAP_MIN && QK_LAYER_TAP_MAX < QK_TO_MIN);
    assert(QK_TO_MAX < QK_MO_MIN && QK_MO_MAX < QK_DEF_LAYER_MIN && QK_DEF_LAYER_MAX < QK_TG_MIN);
    assert(QK_TG_MAX < QK_BOOT && QK_CLEAR_EEPROM < QK_USER_MIN);

    /* T8: TO(1) = 0x5201 activates layer 1 */
    keymap_state_init(&st);
    cfg.keymap[0][4][1] = 0x5201U;
    mat[4] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 10U, &st, &out);
    assert((st.toggle_mask & 0x02U) != 0U);

    /* DF(2) = 0x5242 sets default layer RAM-only; TO(0) does not clobber it */
    keymap_state_init(&st);
    cfg.keymap[0][4][2] = 0x5242U;
    mat[4] = (1U << 2);
    keymap_process_matrix(&cfg, mat, 20U, &st, &out);
    assert(st.default_layer == 2U);
    mat[4] = 0U;
    keymap_process_matrix(&cfg, mat, 25U, &st, &out);
    cfg.keymap[0][4][3] = 0x5200U; /* TO(0) */
    mat[4] = (1U << 3);
    keymap_process_matrix(&cfg, mat, 30U, &st, &out);
    assert(st.default_layer == 2U);
    keymap_state_reset_keys(&st);
    assert(st.default_layer == 2U);
    cfg = g_dk6064_defaults;

    /* T6: two taps released in the same scan both survive */
    keymap_state_init(&st);
    memset(mat, 0, sizeof(mat));
    cfg.keymap[0][3][1] = 0x4104U; /* LT(1, KC_A) */
    cfg.keymap[0][3][2] = 0x4105U; /* LT(1, KC_B) */
    mat[3] = (1U << 1) | (1U << 2);
    keymap_process_matrix(&cfg, mat, 100U, &st, &out);
    mat[3] = 0U;
    keymap_process_matrix(&cfg, mat, 110U, &st, &out);
    keymap_process_matrix(&cfg, mat, 115U, &st, &out);
    assert(out.keys[0] == 0x04U && out.keys[1] == 0x05U);
    keymap_process_matrix(&cfg, mat, 130U, &st, &out);
    assert(!keymap_has_pending_tap(&st));

    /* C2: MT(LCTL, KC_MUTE) tap and LCTL(KC_VOLU) never emit raw 0xA8 / 0xA9 */
    keymap_state_init(&st);
    cfg.keymap[0][3][1] = 0x21A8U; /* v6 MT(MOD_LCTL, KC_MUTE) */
    mat[3] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 200U, &st, &out);
    mat[3] = 0U;
    keymap_process_matrix(&cfg, mat, 210U, &st, &out);
    assert(!keymap_has_pending_tap(&st) && out.keys[0] == 0U);
    cfg.keymap[0][3][1] = 0x01A9U; /* LCTL(KC_VOLU) */
    mat[3] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 220U, &st, &out);
    assert(out.mods == 0x01U && out.keys[0] == 0U);
    mat[3] = 0U;
    keymap_process_matrix(&cfg, mat, 230U, &st, &out);

    /* C1: every QMK code 0xA5..0xFF is never a raw key; known ones map to consumer/system */
    for (uint16_t kc = 0x00A5U; kc <= 0x00FFU; kc++) {
        if (kc >= KC_LCTRL && kc <= KC_RGUI) continue;
        keymap_state_init(&st);
        cfg.keymap[0][3][1] = kc;
        mat[3] = (1U << 1);
        keymap_process_matrix(&cfg, mat, 300U, &st, &out);
        assert(out.keys[0] == 0U);
        if (kc <= 0x00A7U) assert(out.system_usage != 0U);
        if (kc >= 0x00A8U && kc <= 0x00BEU) assert(out.consumer_usage != 0U);
        mat[3] = 0U;
        keymap_process_matrix(&cfg, mat, 310U, &st, &out);
    }
    /* Raw F13..F24 and keyboard-page volume 0x7F..0x81 still pass as raw keys */
    keymap_state_init(&st);
    cfg.keymap[0][3][1] = 0x0069U; /* F14 (macOS brightness fallback) */
    mat[3] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 400U, &st, &out);
    assert(out.keys[0] == 0x69U && out.ble_extra == 0U);
    mat[3] = 0U;
    keymap_process_matrix(&cfg, mat, 410U, &st, &out);
    cfg = g_dk6064_defaults;

    /* Consumer table */
    assert(keymap_consumer_usage(KC_USER_MAC_MCTL) == 0x029FU);
    assert(keymap_consumer_usage(KC_USER_MAC_LPAD) == 0x02A0U);
    assert(keymap_consumer_usage(KC_USER_MAC_SPOT) == 0x0221U);
    assert(keymap_consumer_usage(KC_USER_MAC_DICT) == 0x00CFU);
    assert(keymap_consumer_usage(KC_USER_MAC_DND) == 0U); /* system page, not consumer */
    assert(keymap_consumer_usage(KC_USER_MAC_LOCK) == 0U);
    assert(keymap_consumer_usage(KC_EJECT) == 0x00B8U);
    assert(keymap_consumer_usage(KC_CALCULATOR) == 0x0192U);
    assert(keymap_consumer_usage(KC_WWW_FAVORITES) == 0x022AU);
    assert(keymap_is_internal_kc(KC_USER_SOFT_LOCK) && keymap_is_internal_kc(QK_BOOT));

    /* Each custom key: action fires, never a raw key in `keys` (except COMBO key) */
    for (uint8_t i = 0; i < KC_USER_COUNT; i++) {
        uint16_t kc = KC_USER(i);
        keymap_state_init(&st);
        cfg.keymap[0][3][1] = kc;
        mat[3] = (1U << 1);
        keymap_process_matrix(&cfg, mat, 500U, &st, &out);
        if (kc == KC_USER_MAC_LOCK) {
            assert(out.mods == 0x09U && out.keys[0] == 0x14U); /* Ctrl+Cmd+Q */
        } else if (kc == KC_USER_MAC_SHOT) {
            assert(out.mods == 0x0AU && out.keys[0] == 0x22U); /* Shift+Cmd+5 */
        } else if (kc == KC_USER_MAC_DND) {
            assert(out.keys[0] == 0U && out.mods == 0U && out.consumer_usage == 0U);
            assert(out.system_changed && out.system_usage == 0x009BU); /* System Do Not Disturb */
        } else {
            assert(out.keys[0] == 0U && out.mods == 0U);
        }
        if (kc == KC_USER_BATT_Q) assert(out.ble_extra == KEYMAP_BLE_EXTRA_BATT);
        if (kc == KC_USER_BT_PAIR) assert(out.ble_extra == KEYMAP_BLE_EXTRA_PAIR);
        if (kc == KC_USER_BT_CH1) assert(out.ble_cmd == BLE_CMD_CH1);
        if (kc == KC_USER_BT_UNPAIR) assert(out.ble_cmd == BLE_CMD_UNPAIR);
        if (kc == KC_USER_SOFT_LOCK) assert(out.req_soft_lock);
        if (kc == KC_USER_MODE_TOG) assert(out.req_toggle_mode);
        if (kc >= KC_USER_MAC_MCTL && kc <= KC_USER_MAC_DICT) assert(out.consumer_usage != 0U);
        mat[3] = 0U;
        keymap_process_matrix(&cfg, mat, 510U, &st, &out);
        assert(out.keys[0] == 0U && out.mods == 0U && out.consumer_usage == 0U && out.ble_extra == 0U);
        assert(out.system_usage == 0U);
    }
    cfg = g_dk6064_defaults;

    /* Defaults: no OS toggle, layers 2..4 empty, Fn+M free */
    assert(cfg.keymap[1][3][8] == KC_NO);
    for (uint8_t l = 2; l < KEYMAP_LAYERS; l++)
        for (uint8_t r = 0; r < MATRIX_ROWS; r++)
            for (uint8_t c = 0; c < MATRIX_COLS; c++) assert(cfg.keymap[l][r][c] == KC_NO);

    /* NV v2 -> v3: legacy F-keys -> USER00..USER08 only, ISO fixed, empty layers untouched */
    flash_store_test_reset_backing();
    dk6064_nv_config_t v2 = g_dk6064_defaults;
    v2.version = 2U;
    v2.light_stop_ms = 77U;
    for (uint8_t c = 0; c < 11U; c++) v2.keymap[4][0][c] = (uint16_t)(0x0069U + c); /* F14..F24 */
    v2.keymap[0][2][12] = 0x0031U;
    v2.keymap[0][3][1] = 0x0031U;
    v2.keymap[1][2][12] = 0x0031U;
    v2.keymap[1][3][1] = 0x0031U;
    v2.crc32 = flash_store_crc32((const uint8_t *)&v2, sizeof(v2) - sizeof(uint32_t));
    flash_store_test_write_raw_slot(0U, &v2);
    dk6064_nv_config_t m;
    flash_store_load(&m, &g_dk6064_defaults);
    assert(m.version == DK6064_NV_VERSION && m.light_stop_ms == 77U && m.host_mode == 0U);
    for (uint8_t c = 0; c < 11U; c++) {
        uint16_t kc = m.keymap[4][0][c];
        if (c == 7U) assert(kc == 0x0070U); /* F21 untouched */
        else assert(kc >= KC_USER(0) && kc <= KC_USER_BATT_Q);
    }
    assert(m.keymap[4][0][0] == KC_USER_BATT_Q && m.keymap[4][0][1] == KC_USER_SOFT_LOCK);
    assert(m.keymap[4][0][9] == KC_USER_BT_CH1 && m.keymap[4][0][10] == KC_USER_BT_PAIR);
    assert(m.keymap[0][2][12] == 0x0032U && m.keymap[0][3][1] == 0x0064U);
    assert(m.keymap[1][2][12] == KC_TRANSPARENT && m.keymap[1][3][1] == KC_TRANSPARENT);
    assert(m.keymap[1][3][8] == KC_NO && m.keymap[2][4][10] == KC_NO);
    /* v2->v3 migration is idempotent on already-v4 keymap */
    dk6064_nv_config_t again = m;
    keymap_migrate_nv_v2_to_v3(&again);
    assert(memcmp(again.keymap, m.keymap, sizeof(m.keymap)) == 0);

    /* Vial GUI startup must terminate: emulate vial-gui reload loops against vial_hid */
    {
        uint8_t rx[32], tx[32];
        vial_actions_t act;
        power_save_ctx_t pwr2;
        power_save_init(&pwr2, true, 0U, &g_mock_ops);
        vial_telemetry_view_t view2 = { .live_matrix = NULL };
        dk6064_nv_config_t vcfg = g_dk6064_defaults;
        /* reload_settings(): while cur != 0xFFFF: query(cur); cur = max(qsid) */
        uint32_t cur = 0U;
        int iterations = 0;
        while (cur != 0xFFFFU) {
            assert(++iterations < 4); /* must stop immediately, not hang */
            memset(rx, 0, 32U);
            rx[0] = 0xFEU; rx[1] = 0x09U; rx[2] = (uint8_t)cur; rx[3] = (uint8_t)(cur >> 8);
            vial_hid_process_packet(rx, tx, &vcfg, &pwr2, &view2, &act);
            for (int x = 0; x < 32; x += 2) {
                uint32_t q = (uint32_t)tx[x] | ((uint32_t)tx[x + 1] << 8);
                if (q > cur) cur = q;
                assert(q == 0xFFFFU); /* no settings advertised */
            }
        }
        /* reload_dynamic(): all counts 0, no features */
        memset(rx, 0, 32U);
        rx[0] = 0xFEU; rx[1] = 0x0DU; rx[2] = 0x00U;
        vial_hid_process_packet(rx, tx, &vcfg, &pwr2, &view2, &act);
        assert(tx[0] == 0U && tx[1] == 0U && tx[2] == 0U && tx[3] == 0U && tx[31] == 0U);
        /* reload_macros_early(): count 0, buffer size 0 -> no buffer reads */
        memset(rx, 0, 32U); rx[0] = 0x0CU;
        vial_hid_process_packet(rx, tx, &vcfg, &pwr2, &view2, &act);
        assert(tx[1] == 0U);
        memset(rx, 0, 32U); rx[0] = 0x0DU;
        vial_hid_process_packet(rx, tx, &vcfg, &pwr2, &view2, &act);
        assert(tx[1] == 0U && tx[2] == 0U);
    }

    printf("PASS: test_v3_keycodes_and_macos\n");
}

static void test_v6_golden_and_v4_migration(void) {
    /* 1. Golden vectors v5 -> v6 */
    for (size_t i = 0; i < sizeof(k_golden_v5_v6) / sizeof(k_golden_v5_v6[0]); i++) {
        assert(keymap_migrate_v5_to_v6_kc(k_golden_v5_v6[i].v5) == k_golden_v5_v6[i].v6);
    }
    /* OSM boundary check: 0x5500..0x551F maps to 0x52A0..0x52BF, 0x5520+ maps to 0x0000 */
    assert(keymap_migrate_v5_to_v6_kc(0x551FU) == 0x52BFU);
    assert(keymap_migrate_v5_to_v6_kc(0x5520U) == 0x0000U);

    /* 2. NV v3 -> v4 migration, save+reload stability, and rollback slot case */
    flash_store_test_reset_backing();
    dk6064_nv_config_t v3 = g_dk6064_defaults;
    v3.version = 3U;
    v3.light_stop_ms = 65U;
    v3.keymap[0][4][10] = 0x5101U; /* v5 MO(1) */
    v3.keymap[1][2][13] = 0x5C00U; /* v5 QK_BOOT */
    v3.keymap[2][0][0]  = 0x6104U; /* v5 MT(MOD_LCTL, KC_A) */
    v3.keymap[2][0][1]  = 0x5F89U; /* v5 USER09 (MAC_MCTL) */
    v3.keymap[2][0][2]  = 0x00F0U; /* v5 KC_MS_U */
    v3.crc32 = flash_store_crc32((const uint8_t *)&v3, sizeof(v3) - sizeof(uint32_t));
    flash_store_test_write_raw_slot(0U, &v3);

    dk6064_nv_config_t loaded;
    flash_store_load(&loaded, &g_dk6064_defaults);
    assert(loaded.version == 4U && loaded.host_mode == 0U && loaded.light_stop_ms == 65U);
    assert(loaded.keymap[0][4][10] == 0x5221U);
    assert(loaded.keymap[1][2][13] == 0x7C00U);
    assert(loaded.keymap[2][0][0]  == 0x2104U);
    assert(loaded.keymap[2][0][1]  == 0x7E09U);
    assert(loaded.keymap[2][0][2]  == 0x00CDU);

    /* Save v4 (slot 1) while v3 remains in slot 0 (rollback scenario) -> v4 loads slot 1 */
    loaded.light_stop_ms = 80U;
    assert(flash_store_save(&loaded));
    dk6064_nv_config_t reloaded;
    flash_store_load(&reloaded, &g_dk6064_defaults);
    assert(reloaded.version == 4U && reloaded.light_stop_ms == 80U && reloaded.keymap[2][0][0] == 0x2104U);

    printf("PASS: test_v6_golden_and_v4_migration\n");
}

static void test_host_mode_and_via13(void) {
    flash_store_test_reset_backing();
    dk6064_nv_config_t cfg;
    flash_store_load(&cfg, &g_dk6064_defaults);
    assert(cfg.host_mode == 0U); /* boot default: HOST_VIAL */

    /* 1. KC_USER_HOST_TOG (USER16 = 0x7E10) fires req_toggle_host without raw keys */
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS] = {0};
    keymap_state_init(&st);
    cfg.keymap[0][3][1] = KC_USER_HOST_TOG;
    mat[3] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 10U, &st, &out);
    assert(out.req_toggle_host && out.keys[0] == 0U && out.mods == 0U);
    mat[3] = 0U;
    keymap_process_matrix(&cfg, mat, 20U, &st, &out);
    cfg = g_dk6064_defaults;

    /* 2. Vial mode (host_mode == 0): 0x01 -> 9, 0x02 0x03 from tx[2], 0x02 0x04/06 & 0x03 0x05 -> 0xFF */
    power_save_ctx_t pwr;
    power_save_init(&pwr, true, 0U, &g_mock_ops);
    uint16_t live_mat[MATRIX_ROWS] = { 0x1234U, 0x5678U, 0x9ABCU, 0xDEF0U, 0x0001U };
    vial_telemetry_view_t view = { .uptime_ms = 100U, .sysclk_mhz = 48U, .live_matrix = live_mat };
    vial_actions_t act;
    uint8_t rx[32], tx[32];

    memset(rx, 0, 32U); rx[0] = 0x01U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[1] == 0x00U && tx[2] == 0x09U);

    memset(rx, 0xBB, 32U); rx[0] = 0x02U; rx[1] = 0x03U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[2] == 0x12U && tx[3] == 0x34U && tx[4] == 0x56U && tx[5] == 0x78U);
    for (int i = 12; i < 32; i++) assert(tx[i] == 0U);

    memset(rx, 0, 32U); rx[0] = 0x02U; rx[1] = 0x04U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, 32U); rx[0] = 0x02U; rx[1] = 0x06U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, 32U); rx[0] = 0x03U; rx[1] = 0x05U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && !act.req_identify);

    /* Invalid 0xFD 0x11 payload rejected without modifying host_mode or saving NV */
    memset(rx, 0, 32U); rx[0] = 0xFDU; rx[1] = 0x11U; rx[2] = 0x02U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[2] == 0xFFU && cfg.host_mode == 0U && !act.req_save_nv && !act.has_host_mode_cmd);

    /* 3. Switch to VIA mode via 0xFD 0x11 0x01 and verify persistence across NV save/load */
    memset(rx, 0, 32U); rx[0] = 0xFDU; rx[1] = 0x11U; rx[2] = 0x01U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[1] == 0x11U && tx[2] == 0x00U && tx[3] == 0x01U);
    assert(act.req_save_nv && act.has_host_mode_cmd && act.host_mode == 1U && cfg.host_mode == 1U);
    assert(flash_store_save(&cfg));

    dk6064_nv_config_t rebooted;
    flash_store_load(&rebooted, &g_dk6064_defaults);
    assert(rebooted.host_mode == 1U);

    /* 4. VIA protocol 13 replies in HOST_VIA */
    memset(rx, 0, 32U); rx[0] = 0x01U;
    vial_hid_process_packet(rx, tx, &rebooted, &pwr, &view, &act);
    assert(tx[1] == 0x00U && tx[2] == 0x0DU);

    memset(rx, 0xAA, 32U); rx[0] = 0x02U; rx[1] = 0x03U; rx[2] = 0x02U; /* offset = row 2 + trailing garbage */
    vial_hid_process_packet(rx, tx, &rebooted, &pwr, &view, &act);
    assert(tx[0] == 0x02U && tx[1] == 0x03U && tx[2] == 0x02U);
    assert(tx[3] == 0x9AU && tx[4] == 0xBCU && tx[5] == 0xDEU && tx[6] == 0xF0U && tx[7] == 0x00U && tx[8] == 0x01U);
    for (int i = 9; i < 32; i++) assert(tx[i] == 0U);

    /* Out-of-range offset >= MATRIX_ROWS returns clean zeros */
    memset(rx, 0xAA, 32U); rx[0] = 0x02U; rx[1] = 0x03U; rx[2] = MATRIX_ROWS;
    vial_hid_process_packet(rx, tx, &rebooted, &pwr, &view, &act);
    assert(tx[0] == 0x02U && tx[1] == 0x03U && tx[2] == MATRIX_ROWS);
    for (int i = 3; i < 32; i++) assert(tx[i] == 0U);

    memset(rx, 0, 32U); rx[0] = 0x02U; rx[1] = 0x04U;
    vial_hid_process_packet(rx, tx, &rebooted, &pwr, &view, &act);
    assert(tx[0] == 0x02U && tx[1] == 0x04U);
    assert(tx[2] == 0x00U && tx[3] == FW_VERSION_MAJOR && tx[4] == FW_VERSION_MINOR && tx[5] == FW_VERSION_PATCH);

    memset(rx, 0, 32U); rx[0] = 0x02U; rx[1] = 0x06U;
    vial_hid_process_packet(rx, tx, &rebooted, &pwr, &view, &act);
    assert(tx[0] == 0x02U && tx[1] == 0x06U);
    assert(tx[2] == 0x00U && tx[3] == 0x00U && tx[4] == 0x00U && tx[5] == 0x08U);

    memset(rx, 0, 32U); rx[0] = 0x03U; rx[1] = 0x05U;
    vial_hid_process_packet(rx, tx, &rebooted, &pwr, &view, &act);
    assert(tx[0] == 0x03U && tx[1] == 0x05U && act.req_identify);

    memset(rx, 0, 32U); rx[0] = 0xFDU; rx[1] = 0x10U;
    vial_hid_process_packet(rx, tx, &rebooted, &pwr, &view, &act);
    assert(tx[7] == 6U && tx[8] == 1U);

    /* Switch back to Vial */
    memset(rx, 0, 32U); rx[0] = 0xFDU; rx[1] = 0x11U; rx[2] = 0x00U;
    vial_hid_process_packet(rx, tx, &rebooted, &pwr, &view, &act);
    assert(rebooted.host_mode == 0U && act.has_host_mode_cmd && act.host_mode == 0U);

    printf("PASS: test_host_mode_and_via13\n");
}

static void test_050_features(void) {
    /* S1: unsupported quantum keycodes (v6) are inert (never leak low byte) */
    static const uint16_t inert_kcs[5] = { 0x7C16U, 0x5284U, 0x52A1U, 0x7E16U, 0x52C4U };
    dk6064_nv_config_t cfg = g_dk6064_defaults;
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS] = {0};

    for (size_t i = 0; i < 5U; i++) {
        keymap_state_init(&st);
        cfg.keymap[0][3][1] = inert_kcs[i];
        mat[3] = (1U << 1);
        keymap_process_matrix(&cfg, mat, 10U, &st, &out);
        assert(out.mods == 0U && out.keys[0] == 0U && out.consumer_usage == 0U && out.system_usage == 0U);
        mat[3] = 0U;
        keymap_process_matrix(&cfg, mat, 20U, &st, &out);
    }

    /* S4: KC_MISSION_CTRL (0x00C1) and KC_LAUNCHPAD (0x00C2) */
    assert(keymap_consumer_usage(KC_MISSION_CTRL) == 0x029FU);
    assert(keymap_consumer_usage(KC_LAUNCHPAD) == 0x02A0U);
    keymap_state_init(&st);
    cfg.keymap[0][3][1] = KC_MISSION_CTRL;
    mat[3] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 30U, &st, &out);
    assert(out.consumer_usage == 0x029FU && out.keys[0] == 0U);
    mat[3] = 0U;
    keymap_process_matrix(&cfg, mat, 40U, &st, &out);
    cfg.keymap[0][3][1] = KC_LAUNCHPAD;
    mat[3] = (1U << 1);
    keymap_process_matrix(&cfg, mat, 50U, &st, &out);
    assert(out.consumer_usage == 0x02A0U && out.keys[0] == 0U);

    /* S2: 0xFD 0x10 firmware version query & bcdDevice */
    assert(DK6064_USB_BCD == FW_USB_BCD && (DK6064_USB_BCD & 0xF000U) == 0x9000U);
    power_save_ctx_t pwr;
    power_save_init(&pwr, true, 0U, &g_mock_ops);
    vial_telemetry_view_t view = { .live_matrix = NULL };
    vial_actions_t act;
    uint8_t rx[32] = {0}, tx[32] = {0};
    rx[0] = 0xFDU; rx[1] = 0x10U;
    vial_hid_process_packet(rx, tx, &cfg, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[1] == 0x10U && tx[2] == 0x00U);
    assert(tx[3] == FW_VERSION_MAJOR && tx[4] == FW_VERSION_MINOR && tx[5] == FW_VERSION_PATCH);
    assert(tx[6] == DK6064_NV_VERSION && tx[7] == 6U && tx[8] == 0U);
    assert(tx[14] == 'c' && tx[15] == 'f' && tx[16] == 'w');

    printf("PASS: test_050_features\n");
}

static void test_led_nonblocking_pattern(void) {
    led_init();
    assert(!led_is_blinking());

    /* BLE mode keeps PIN_LED_MODE OFF even with all flags enabled and wake pulse */
    led_pulse_ble_wake(100U);
    led_update(false, false, true, LED_FLAGS_DEFAULT, 110U);
    assert(led_test_get_state(PIN_LED_POWER));
    assert(!led_test_get_state(PIN_LED_MODE));
    assert(led_test_get_state(PIN_LED_CAPS));

    /* Non-blocking 2-blink pattern (HOST_VIA): period = 160ms (80 on, 80 off), total = 320ms */
    led_blink_esc(2U, 200U);
    assert(led_is_blinking());
    led_update(true, false, true, LED_FLAGS_DEFAULT, 210U);
    assert(led_test_get_state(PIN_LED_POWER) && !led_test_get_state(PIN_LED_MODE) && !led_test_get_state(PIN_LED_CAPS));
    led_update(true, false, true, LED_FLAGS_DEFAULT, 290U);
    assert(!led_test_get_state(PIN_LED_POWER) && led_is_blinking());
    led_update(true, false, true, LED_FLAGS_DEFAULT, 370U);
    assert(led_test_get_state(PIN_LED_POWER) && led_is_blinking());
    led_update(true, false, true, LED_FLAGS_DEFAULT, 520U);
    assert(!led_is_blinking());
    /* After pattern completes in USB mode, normal USB LEDs resume */
    assert(led_test_get_state(PIN_LED_POWER) && led_test_get_state(PIN_LED_MODE) && led_test_get_state(PIN_LED_CAPS));

    /* 3-blink identify pattern (480ms total) */
    led_blink_esc(3U, 1000U);
    assert(led_is_blinking());
    led_update(false, false, false, LED_FLAGS_DEFAULT, 1400U);
    assert(!led_test_get_state(PIN_LED_POWER) && led_is_blinking());
    led_update(false, false, false, LED_FLAGS_DEFAULT, 1480U);
    assert(!led_is_blinking() && !led_test_get_state(PIN_LED_MODE));

    printf("PASS: test_led_nonblocking_pattern\n");
}

int main(void) {
    assert(sizeof(dk6064_nv_config_t) % 4U == 0U);
    test_debounce();
    test_keymap_and_ble_frames();
    test_power_fsm();
    test_flash_and_vial();
    test_soft_lock();
    test_v3_keycodes_and_macos();
    test_050_features();
    test_v6_golden_and_v4_migration();
    test_host_mode_and_via13();
    test_led_nonblocking_pattern();
    printf("ALL DK6064 HOST UNIT TESTS PASSED\n");
    return 0;
}
