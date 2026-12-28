#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "hal/image_check.h"
#include "protocol/vial_def.h"
#include "tusb.h"
#include "class/hid/hid_device.h"

#define EXTI_VBUS_PIN 14U
#define EXTI_UART_PIN 10U

bool tud_remote_wakeup(void) {
    return true;
}

void tud_task(void) {
}

static uint16_t read_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8U);
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8U)
        | ((uint32_t)p[2] << 16U)
        | ((uint32_t)p[3] << 24U);
}

static const uint8_t s_rows[] = { PIN_ROW_0, PIN_ROW_1, PIN_ROW_2, PIN_ROW_3, PIN_ROW_4 };
static const uint8_t s_cols[] = {
    PIN_COL_0, PIN_COL_1, PIN_COL_2, PIN_COL_3, PIN_COL_4, PIN_COL_5, PIN_COL_6, PIN_COL_7,
    PIN_COL_8, PIN_COL_9, PIN_COL_10, PIN_COL_11, PIN_COL_12, PIN_COL_13, PIN_COL_14
};

static void claim(bool used[256], uint8_t pin) {
    assert(!used[pin]);
    used[pin] = true;
}

static void test_pins_do_not_conflict(void) {
    static const uint8_t other[] = {
        PIN_VBUS_DET, PIN_LED_ESC, PIN_LED_CAPS, PIN_WK_PIN, PIN_HSE_IN, PIN_HSE_OUT,
        PA(9U), PA(10U), PA(11U), PA(12U), PA(13U), PA(14U)
    };
    bool used[256] = { false };
    size_t i;

    assert(sizeof(s_rows) == MATRIX_ROWS && sizeof(s_cols) == MATRIX_COLS);
    for (i = 0U; i < sizeof(s_rows); i++) {
        claim(used, s_rows[i]);
    }
    for (i = 0U; i < sizeof(s_cols); i++) {
        claim(used, s_cols[i]);
    }
    for (i = 0U; i < sizeof(other); i++) {
        claim(used, other[i]);
    }
}

static void test_row_wake_lines_match_pins(void) {
    uint32_t all = 0UL;
    uint8_t i;

    for (i = 0U; i < MATRIX_ROWS; i++) {
        uint32_t line = rtc_lpm_row_mask_to_exti((uint8_t)(1U << i));

        assert(PIN_PORT(s_rows[i]) == PIN_PORT_A);
        assert(line == (1UL << PIN_NUM(s_rows[i])));
        all |= line;
    }
    assert(rtc_lpm_row_mask_to_exti(0x1FU) == all);
    assert(rtc_lpm_row_mask_to_exti(0U) == 0UL);
    assert(PIN_NUM(PIN_VBUS_DET) == EXTI_VBUS_PIN);
    assert((all & ((1UL << EXTI_VBUS_PIN) | (1UL << EXTI_UART_PIN))) == 0UL);
}

static void test_wake_pulse_and_sleep_frame(void) {
    static const uint8_t frame[5] = { 0xFDU, 0x12U, 0x5AU, 0xA5U, 0xFFU };
    uint8_t tx[32];
    uint16_t n;
    uint32_t t0;

    gpio_test_reset();
    uart_ble_test_reset();
    uart_ble_init(16000000UL);
    wk_pin_init();
    assert(!wk_pin_is_high() && !gpio_test_get_out(PIN_WK_PIN));

    t0 = millis();
    wk_pin_set(true);
    assert(millis() - t0 >= UART_BLE_WK_PULSE_MS);
    assert(wk_pin_is_high());
    assert(!gpio_test_get_out(PIN_WK_PIN));

    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    wk_pin_sleep_edge(50UL);
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n >= sizeof(frame));
    assert(memcmp(&tx[n - sizeof(frame)], frame, sizeof(frame)) == 0);
    assert(!wk_pin_is_high() && !gpio_test_get_out(PIN_WK_PIN));
    assert(uart_ble_test_sleep_edge_count() == 1UL);
}

static void test_saved_settings_belong_to_this_board(void) {
    mtkb60ble_nv_config_t def;
    mtkb60ble_nv_config_t got;

    flash_store_test_reset();
    flash_store_fill_defaults(&def);
    assert(def.magic == 0x444B3632UL);
    assert(def.layout_options == 0x004FU);
    assert(def.debounce_flags == 0U);

    def.version = NV_VERSION_EAGER_DEF;
    def.debounce_flags = 1U;
    def.light_stop_ms = 77U;
    def.crc32 = flash_store_compute_crc(&def);
    memcpy(flash_store_test_raw(), &def, sizeof(def));
    flash_store_load(&got, 0);
    assert(got.version == NV_VERSION && got.debounce_flags == 0U && got.light_stop_ms == 77U);

    {
        static const uint16_t pairs[][2] = {
            {0x15U, 0x4FU}, {0x12U, 0x50U}, {0x00U, 0x0CU}, {0x08U, 0x2CU}, {0x04U, 0x0EU}, {0x1FU, 0x73U}, {0xFFFFU, 0x73U},
        };
        uint32_t i;
        for (i = 0U; i < sizeof(pairs) / sizeof(pairs[0]); ++i) {
            def.version = NV_VERSION_FLAT_LAYOUT;
            def.layout_options = pairs[i][0];
            def.crc32 = flash_store_compute_crc(&def);
            memcpy(flash_store_test_raw(), &def, sizeof(def));
            flash_store_load(&got, 0);
            assert(got.version == NV_VERSION && got.layout_options == pairs[i][1] && got.debounce_flags == 1U);
        }
        def.version = NV_VERSION;
        def.crc32 = flash_store_compute_crc(&def);
        memcpy(flash_store_test_raw(), &def, sizeof(def));
        flash_store_load(&got, 0);
        assert(got.layout_options == 0xFFFFU);
    }

    def.magic = 0x4D543630UL;
    def.crc32 = flash_store_compute_crc(&def);
    memcpy(flash_store_test_raw(), &def, sizeof(def));
    flash_store_load(&got, 0);
    assert(got.light_stop_ms != 77U);
}

static void test_bootloader_limits(void) {
    assert(BOOT_RAM_MAGIC_ADDR == 0x2000FFFCUL);
    assert(BOOT_RAM_MAGIC_UF2 == 0xF01669EFUL);
    assert(BOOT_STACK_MAX_ADDR <= 0x2000FFF0UL);
}

static void test_dk6064_keymap_unlock_and_custom_keys(void) {
    mtkb60ble_nv_config_t nv;
    keymap_state_t km;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS];

    flash_store_test_reset();
    flash_store_fill_defaults(&nv);
    keymap_state_init(&km);

    memset(mat, 0, sizeof(mat));
    mat[SPACE_ROW] = (uint16_t)(1U << 4U);
    mat[KEY_U_ROW] = (uint16_t)(1U << KEY_U_COL);
    assert(keymap_check_unlock_combo(mat));
    assert(keymap_unlock_wake_held(mat));

    mat[SPACE_ROW] = (uint16_t)(1U << 7U);
    assert(keymap_check_unlock_combo(mat));
    mat[SPACE_ROW] = (uint16_t)(1U << 8U);
    assert(keymap_check_unlock_combo(mat));

    memset(mat, 0, sizeof(mat));
    mat[SPACE_ROW] = (uint16_t)(1U << 3U);
    assert(!keymap_unlock_wake_held(mat));
    mat[KEY_U_ROW] = (uint16_t)(1U << KEY_U_COL);
    assert(!keymap_check_unlock_combo(mat));
    assert(keymap_unlock_wake_held(mat));

    memset(mat, 0, sizeof(mat));
    mat[4] = (uint16_t)(1U << 12U);
    mat[1] = (uint16_t)(1U << 8U);
    keymap_process_matrix(&nv, mat, 100UL, &km, &out);
    assert(out.action_event == KC_USER_RF_24G);

    memset(mat, 0, sizeof(mat));
    keymap_process_matrix(&nv, mat, 110UL, &km, &out);
    mat[4] = (uint16_t)(1U << 12U);
    mat[2] = (uint16_t)(1U << 10U);
    keymap_process_matrix(&nv, mat, 120UL, &km, &out);
    assert(out.action_event == KC_USER_BT_CH1);

    memset(mat, 0, sizeof(mat));
    mat[4] = (uint16_t)(1U << 12U);
    mat[4] |= (uint16_t)(1U << 7U);
    assert(keymap_kc_physically_held(&nv, mat, QK_BOOT));
}

static void test_dk6064_vial_usb_leds_and_app(void) {
#if ENABLE_VIAL
    static const uint8_t expected_uid[8] = VIAL_UID_BYTES;
#endif
    const uint8_t *desc = 0;
    uint8_t rx[32];
    uint8_t tx[32];
    uint8_t uart_tx[64];
    uint8_t raw_out[32];
    uint16_t n;
    vial_telemetry_view_t view;
    vial_actions_t act;

    memset(&g_app, 0, sizeof(g_app));
    app_ctx_init();
    clock_test_set_millis(2000UL);
    gpio_test_reset();
    gpio_clocks_init();
    gpio_cfg(PIN_VBUS_DET, GPIO_MODE_IN, GPIO_PULL_DOWN, GPIO_SPEED_LOW, 0U);
    gpio_test_set_pin(PIN_VBUS_DET, true);
    rtc_lpm_test_reset();
    rtc_lpm_init();
    adc_batt_test_set_hw_raw(1527U, 1527U);
    adc_batt_init(&g_app.batt);
    adc_batt_sample_hw(&g_app.batt);
    flash_store_test_reset();
    flash_store_fill_defaults(&g_app.nv_def);
    flash_store_load(&g_app.nv, &g_app.nv_def);
    app_sync_ps_cfg_from_nv();
    matrix_init();
    matrix_debounce_init(&g_app.db);
    keymap_state_init(&g_app.km);
    led_init();
    wk_pin_init();
    uart_ble_test_reset();
    uart_ble_init(16000000UL);
    vial_hid_init();
    usb_hid_fifo_init();
    usb_hid_test_set_mounted(true);
    usb_hid_test_set_ready(true, true);
    ble_bridge_test_reset_stats();
    ble_bridge_init(&g_app.ble);
    power_save_init(&g_app.pwr, &g_app.ps_cfg, true, millis(), &app_ps_ops);

    assert(usb_desc_get_shared_report_desc(&desc) > 0U && desc != 0);
    assert(usb_desc_get_raw_report_desc(&desc) > 0U && desc != 0);

    led_set_raw(true, true);
    assert(!gpio_test_get_out(PIN_LED_ESC) && !gpio_test_get_out(PIN_LED_CAPS));
    led_set_raw(false, false);
    assert(gpio_test_get_out(PIN_LED_ESC) && gpio_test_get_out(PIN_LED_CAPS));

    memset(&view, 0, sizeof(view));
    view.uptime_ms = millis();
    view.matrix_bits[UNLOCK_ROW_0] = (uint16_t)(1U << UNLOCK_COL_0);
    view.matrix_bits[UNLOCK_ROW_1] = (uint16_t)(1U << UNLOCK_COL_1);
    memset(rx, 0, sizeof(rx));
    rx[0] = 0x01U;
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    assert(tx[1] == 0x00U && tx[2] == (ENABLE_VIA ? 0x0DU : 0x09U));

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x00U;
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
#if ENABLE_VIAL
    assert(read_le32(&tx[0]) == VIAL_PROTOCOL_VER);
    assert(memcmp(&tx[4], expected_uid, 8U) == 0);
#else
    assert(read_le32(&tx[0]) == 0xFFFFFFFFUL);
#endif

    rx[1] = 0x06U;
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    rx[1] = 0x07U;
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    clock_test_advance_ms(VIAL_UNLOCK_HOLD_MS);
    view.uptime_ms = millis();
    vial_hid_process_packet(rx, tx, &g_app.nv, &g_app.pwr, &view, &act);
    assert(tx[0] == 1U && vial_hid_is_unlocked());

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x10U;
    app_on_raw_rx(rx);
    assert(app_process_raw_hid_request(millis(), true));
    assert(usb_hid_test_take_raw(raw_out));
    assert(raw_out[3] == FW_VERSION_MAJOR && raw_out[4] == FW_VERSION_MINOR && raw_out[5] == FW_VERSION_PATCH);
    assert(read_le16(&raw_out[14]) == USB_BCD_DEVICE);

    (void)uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    app_handle_keymap_action_event(KC_USER_RF_24G, millis(), true);
    assert(g_app.rf24_win.pending && g_app.pwr.override == TRANSPORT_FORCE_BLE);
    n = uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    assert(n >= 11U && uart_tx[n - 10U] == BLE_BRIDGE_CMD_RF24_MODE && uart_tx[n - 1U] == 0xFFU);

    assert(USB_VID == 0x45D4U && USB_PID == 0x0111U);
    assert(strcmp(BOARD_USB_MANUFACTURER, "DK6064-Custom") == 0);
    assert(strcmp(BOARD_USB_PRODUCT, "DK6064") == 0);
    assert(VIAL_DEF_XZ_LEN > 64UL);
    assert(PIN_ROW_0 == PA(1U) && PIN_COL_0 == PB(4U) && PIN_COL_7 == PB(10U));

    {
        keymap_output_t kout;
        uint8_t rep_id = 0U;
        uint8_t rep_len = 0U;
        uint8_t rep_buf[22];

        while (usb_hid_test_take_shared(&rep_id, &rep_len, rep_buf)) {
        }
        g_app.pwr.active_is_usb = true;
        usb_hid_test_set_mounted(true);
        usb_hid_test_set_ready(true, true);
        memset(&kout, 0, sizeof(kout));
        kout.keys[0] = 0x04U;
        app_dispatch_keyboard_output(&kout, millis());
        assert(usb_hid_test_take_shared(&rep_id, &rep_len, rep_buf));
        assert(rep_id == USB_HID_REPORT_ID_6KRO && rep_len == 8U && rep_buf[2] == 0x04U);
    }
}

#ifndef BUILT_BIN_PATH
#define BUILT_BIN_PATH "build/dk6064.bin"
#endif

static void test_dk6064_built_binary_verify(void) {
    static uint8_t img[65536];
    FILE *fp = fopen(BUILT_BIN_PATH, "rb");
    size_t n;

    assert(fp != 0);
    n = fread(img, 1U, sizeof(img), fp);
    fclose(fp);
    assert(n >= 256U && n <= APP_FLASH_MAX_LEN);
    assert(image_check_verify(img) == IMAGE_CHECK_OK);
}

int main(void) {
    test_pins_do_not_conflict();
    test_row_wake_lines_match_pins();
    test_wake_pulse_and_sleep_frame();
    test_saved_settings_belong_to_this_board();
    test_bootloader_limits();
    test_dk6064_keymap_unlock_and_custom_keys();
    test_dk6064_vial_usb_leds_and_app();
    test_dk6064_built_binary_verify();
    printf("test_board (dk6064): PASS\n");
    return 0;
}
