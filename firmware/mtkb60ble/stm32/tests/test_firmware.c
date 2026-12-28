#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "hal/image_check.h"
#include "protocol/vial_def.h"
#include "tusb.h"
#include "class/hid/hid_device.h"

void tud_suspend_cb(bool remote_wakeup_en);
void tud_resume_cb(void);
void tud_mount_cb(void);
void tud_umount_cb(void);

bool tud_remote_wakeup(void) {
    return true;
}

void tud_task(void) {
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8U)
        | ((uint32_t)p[2] << 16U)
        | ((uint32_t)p[3] << 24U);
}

static void write_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8U) & 0xFFU);
    p[2] = (uint8_t)((v >> 16U) & 0xFFU);
    p[3] = (uint8_t)((v >> 24U) & 0xFFU);
}

static void test_crc32_mpeg2_vectors(void) {
    static const uint32_t vec8[2] = { 0x34333231UL, 0x38373635UL };
    static const uint8_t vec9[9] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
    uint32_t c8 = hw_crc32_mpeg2_words(vec8, 2U, 0xFFFFFFFFUL, 0xFFFFFFFFUL);
    uint32_t crc9 = 0xFFFFFFFFUL;
    uint32_t i;
    uint32_t bit;

    assert(c8 == 0x49E3C2FBUL);

    for (i = 0U; i < 9U; ++i) {
        crc9 ^= (uint32_t)vec9[i] << 24U;
        for (bit = 0U; bit < 8U; ++bit) {
            if ((crc9 & 0x80000000UL) != 0UL) {
                crc9 = (crc9 << 1U) ^ 0x04C11DB7UL;
            } else {
                crc9 <<= 1U;
            }
        }
    }
    assert(crc9 == 0x0376E6E7UL);
}

static void test_image_check_verify(void) {
    uint8_t img[512];
    uint32_t crc;
    uint32_t i;

    for (i = 0U; i < sizeof(img); ++i) {
        img[i] = (uint8_t)(i & 0xFFU);
    }
    write_le32(img + 0x1CU, 0UL);
    write_le32(img + 0x20U, 0UL);
    assert(image_check_verify(img) == IMAGE_CHECK_UNSTAMPED);

    crc = hw_crc32_mpeg2_words((const uint32_t *)(const void *)img, 128U, 7U, 8U);
    assert(crc == 0xDD644BB5UL);
    write_le32(img + 0x1CU, crc);
    write_le32(img + 0x20U, 512UL);
    assert(image_check_verify(img) == IMAGE_CHECK_OK);

    img[100] ^= 0x01U;
    assert(image_check_verify(img) == IMAGE_CHECK_BAD);
    img[100] ^= 0x01U;

    write_le32(img + 0x20U, 508UL);
    assert(image_check_verify(img) == IMAGE_CHECK_BAD);
    write_le32(img + 0x20U, 0x10004UL);
    assert(image_check_verify(img) == IMAGE_CHECK_BAD);
    write_le32(img + 0x20U, 513UL);
    assert(image_check_verify(img) == IMAGE_CHECK_BAD);
    assert(image_check_verify(0) == IMAGE_CHECK_BAD);
    assert(read_le32(img + 0x1CU) == crc);
}

#ifndef BUILT_BIN_PATH
#define BUILT_BIN_PATH "build/mtkb60ble.bin"
#endif

static void test_real_built_binary_verify(void) {
    uint8_t buf[APP_FLASH_MAX_LEN];
    FILE *fp = fopen(BUILT_BIN_PATH, "rb");
    size_t n;

    assert(fp != 0);
    n = fread(buf, 1U, sizeof(buf), fp);
    fclose(fp);
    assert(n >= 0x200U && n <= APP_FLASH_MAX_LEN);
    assert(image_check_verify(buf) == IMAGE_CHECK_OK);
}

static void test_fault_guard_escalation(void) {
    uint32_t frame[8] = { 0UL, 0UL, 0UL, 0UL, 0UL, 0UL, 0x08011234UL, 3UL };
    fault_guard_snapshot_t snap;

    fault_guard_test_reset();
    fault_guard_handler_c(frame);
    fault_guard_read(&snap);
    assert(snap.magic_consec == (FAULT_GUARD_MAGIC | 1UL));
    assert(snap.ipsr == 3UL);
    assert(snap.pc == 0x08011234UL);
    assert(snap.total_count == 1UL);
    assert(fault_guard_test_reset_calls() == 1UL);
    assert(fault_guard_test_uf2_calls() == 0UL);

    fault_guard_handler_c(frame);
    assert(fault_guard_test_reset_calls() == 2UL);
    assert(fault_guard_test_uf2_calls() == 0UL);

    fault_guard_handler_c(frame);
    fault_guard_read(&snap);
    assert(snap.magic_consec == (FAULT_GUARD_MAGIC | 3UL));
    assert(snap.total_count == 3UL);
    assert(fault_guard_test_reset_calls() == 2UL);
    assert(fault_guard_test_uf2_calls() == 1UL);

    fault_guard_mark_healthy();
    fault_guard_read(&snap);
    assert(snap.magic_consec == FAULT_GUARD_MAGIC);
    assert(snap.total_count == 3UL);

    fault_guard_handler_c(frame);
    fault_guard_handler_c(frame);
    assert(fault_guard_test_uf2_calls() == 1UL);
    fault_guard_handler_c(frame);
    assert(fault_guard_test_uf2_calls() == 2UL);
}

static void test_matrix_debounce_eager_and_symmetric(void) {
    matrix_debounce_t db;
    uint16_t raw[MATRIX_ROWS] = { 0 };

    matrix_debounce_init(&db);
    raw[0] = 0x0001U;
    assert(matrix_debounce_step(raw, 10UL, 5U, true, &db));
    assert(db.debounced[0] == 0x0001U);
    assert(matrix_is_debouncing(&db));

    raw[0] = 0x0000U;
    assert(!matrix_debounce_step(raw, 12UL, 5U, true, &db));
    assert(db.debounced[0] == 0x0001U);

    raw[0] = 0x0001U;
    assert(!matrix_debounce_step(raw, 15UL, 5U, true, &db));
    assert(db.debounced[0] == 0x0001U);
    assert(!matrix_is_debouncing(&db));

    raw[0] = 0x0000U;
    assert(!matrix_debounce_step(raw, 20UL, 5U, true, &db));
    assert(db.debounced[0] == 0x0001U);
    assert(matrix_is_debouncing(&db));
    raw[0] = 0x0001U;
    assert(!matrix_debounce_step(raw, 22UL, 5U, true, &db));
    raw[0] = 0x0000U;
    assert(!matrix_debounce_step(raw, 23UL, 5U, true, &db));
    assert(db.debounced[0] == 0x0001U);
    assert(!matrix_debounce_step(raw, 27UL, 5U, true, &db));
    assert(matrix_debounce_step(raw, 28UL, 5U, true, &db));
    assert(db.debounced[0] == 0x0000U);
    assert(!matrix_is_debouncing(&db));

    raw[1] = 0x0002U;
    assert(matrix_debounce_step(raw, 40UL, 5U, true, &db));
    raw[1] = 0x0000U;
    assert(!matrix_debounce_step(raw, 44UL, 5U, true, &db));
    assert(!matrix_debounce_step(raw, 45UL, 5U, true, &db));
    assert(db.debounced[1] == 0x0002U);
    raw[1] = 0x0002U;
    assert(!matrix_debounce_step(raw, 46UL, 5U, true, &db));
    assert(!matrix_debounce_step(raw, 50UL, 5U, true, &db));
    assert(db.debounced[1] == 0x0002U);
    assert(!matrix_is_debouncing(&db));

    raw[1] = 0x0000U;
    assert(!matrix_debounce_step(raw, 60UL, 5U, true, &db));
    assert(!matrix_debounce_step(raw, 64UL, 5U, true, &db));
    assert(db.debounced[1] == 0x0002U);
    assert(matrix_debounce_step(raw, 65UL, 5U, true, &db));
    assert(db.debounced[1] == 0x0000U);

    matrix_debounce_init(&db);
    raw[2] = 0x0004U;
    assert(!matrix_debounce_step(raw, 100UL, 5U, false, &db));
    assert(matrix_is_debouncing(&db));
    assert(!matrix_debounce_step(raw, 104UL, 5U, false, &db));
    assert(matrix_debounce_step(raw, 105UL, 5U, false, &db));
    assert(db.debounced[2] == 0x0004U);
    assert(!matrix_is_debouncing(&db));

    matrix_debounce_init(&db);
    raw[3] = 0x0001U;
    assert(!matrix_debounce_step(raw, 200UL, 0U, false, &db));
    assert(matrix_debounce_step(raw, 201UL, 0U, false, &db));
    raw[3] = 0x0002U;
    assert(!matrix_debounce_step(raw, 300UL, 50U, false, &db));
    assert(!matrix_debounce_step(raw, 319UL, 50U, false, &db));
    assert(matrix_debounce_step(raw, 320UL, 50U, false, &db));

    gpio_test_reset();
    matrix_init();
    matrix_scan_raw(raw);
    assert(raw[0] == 0U && raw[4] == 0U);
    gpio_test_set_pin(PIN_COL_0, false);
    matrix_scan_raw(raw);
    assert((raw[0] & 0x0001U) != 0U);
    gpio_test_reset();
    matrix_prepare_stop_wake_masked((uint8_t)(1U << SPACE_ROW), (uint16_t)(1U << 6U));
    assert(gpio_test_get_out(PIN_COL_6));
    assert(!matrix_masked_row_high((uint8_t)(1U << SPACE_ROW)));
    gpio_test_set_pin(PIN_ROW_4, true);
    assert(matrix_masked_row_high((uint8_t)(1U << SPACE_ROW)));
    gpio_test_reset();
    gpio_set_unused_analog();
    assert(gpio_test_get_mode(PIN_USB_DM) == GPIO_MODE_ANALOG && gpio_test_get_mode(PIN_USB_DP) == GPIO_MODE_ANALOG);
    assert(gpio_test_get_mode(PD(2U)) == GPIO_MODE_ANALOG);
    assert(gpio_test_get_mode(PIN_SWDIO) == GPIO_MODE_IN && gpio_test_get_mode(PIN_SWCLK) == GPIO_MODE_IN);
    clock_test_set_usb_fail(false);
    assert(clock_enter_usb_48mhz());
    assert(gpio_test_get_mode(PIN_HSE_IN) == GPIO_MODE_IN && gpio_test_get_mode(PIN_HSE_OUT) == GPIO_MODE_IN);
    clock_init_hsi_16mhz();
    assert(gpio_test_get_mode(PIN_HSE_IN) == GPIO_MODE_ANALOG && gpio_test_get_mode(PIN_HSE_OUT) == GPIO_MODE_ANALOG);
    clock_test_set_usb_fail(true);
    assert(!clock_enter_usb_48mhz());
    assert(gpio_test_get_mode(PIN_HSE_IN) == GPIO_MODE_ANALOG && gpio_test_get_mode(PIN_HSE_OUT) == GPIO_MODE_ANALOG);
    clock_test_set_usb_fail(false);
    gpio_test_reset();
    matrix_restore_after_stop();
}

static void test_led_blink_timeline(void) {
    led_init();
    led_blink_pattern(2U, 50U, 50U, 100UL);
    assert(led_is_blinking());
    assert(led_test_esc_on());

    led_all_off();
    assert(led_is_blinking());
    assert(led_test_esc_on());

    led_update(true, false, true, LED_FLAG_USB_LEDS | LED_FLAG_WAKE_BLINK, 120UL);
    assert(led_test_esc_on());
    assert(led_test_caps_on());

    led_update(true, false, true, LED_FLAG_USB_LEDS | LED_FLAG_WAKE_BLINK, 150UL);
    assert(!led_test_esc_on());
    assert(led_is_blinking());

    led_update(true, false, false, LED_FLAG_USB_LEDS | LED_FLAG_WAKE_BLINK, 200UL);
    assert(led_test_esc_on());

    led_update(true, false, false, LED_FLAG_USB_LEDS | LED_FLAG_WAKE_BLINK, 250UL);
    assert(!led_is_blinking());
    assert(led_test_esc_on());

    led_update(true, true, true, LED_FLAG_USB_LEDS, 260UL);
    assert(!led_test_esc_on());
    assert(!led_test_caps_on());

    led_update(false, false, true, LED_FLAG_USB_LEDS, 280UL);
    assert(!led_test_esc_on());
    assert(!led_test_caps_on());

    led_update(true, false, true, 0U, 290UL);
    assert(!led_test_esc_on());
    assert(!led_test_caps_on());

    led_blink_pattern(1U, 40U, 40U, 300UL);
    led_update(false, false, true, LED_FLAG_BLE_CAPS | LED_FLAG_WAKE_BLINK, 310UL);
    assert(led_test_esc_on());
    assert(led_test_caps_on());
    led_update(false, false, true, LED_FLAG_BLE_CAPS | LED_FLAG_WAKE_BLINK, 345UL);
    assert(!led_is_blinking());
    assert(!led_test_esc_on());
    assert(led_test_caps_on());
}

static void init_test_cfg(mtkb60ble_nv_config_t *cfg) {
    uint8_t l;
    uint8_t r;
    uint8_t c;

    memset(cfg, 0, sizeof(*cfg));
    for (l = 0U; l < KEYMAP_LAYERS; ++l) {
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            for (c = 0U; c < MATRIX_COLS; ++c) {
                cfg->keymap[l][r][c] = (l == 0U) ? KC_NO : KC_TRANSPARENT;
            }
        }
    }
    cfg->magic = NV_MAGIC;
    cfg->version = NV_VERSION;
    cfg->qsid_07_tapping_term_ms = 200U;
    cfg->qsid_02_combo_term_ms = 50U;
    cfg->qsid_21_magic = 0UL;
    cfg->keymap[0][0][0] = KC_ESC;
    cfg->keymap[0][0][1] = KC_A;
    cfg->keymap[0][0][2] = QK_MT(0x02U, 0x05U);
    cfg->keymap[0][0][3] = QK_LT(1U, 0x2CU);
    cfg->keymap[0][0][4] = QK_MO(1U);
    cfg->keymap[0][0][5] = 0x0006U;
    cfg->keymap[0][0][6] = 0x0007U;
    cfg->keymap[0][0][7] = 0x0008U;
    cfg->keymap[0][0][8] = 0x0009U;
    cfg->keymap[0][0][9] = 0x000AU;
    cfg->keymap[0][0][10] = 0x000BU;
    cfg->keymap[0][0][11] = 0x000CU;
    cfg->keymap[0][0][12] = QK_GRAVE_ESC;
    cfg->keymap[0][0][13] = 0x0080U;
    cfg->keymap[0][0][14] = 0x00A4U;
    cfg->keymap[0][1][0] = 0x0104U;
    cfg->keymap[0][1][1] = 0x00A6U;
    cfg->keymap[0][1][2] = 0x00A8U;
    cfg->keymap[0][1][3] = 0x00C2U;
    cfg->keymap[0][1][4] = KC_USER_MAC_SHOT;
    cfg->keymap[0][1][5] = QK_TO(2U);
    cfg->keymap[0][1][6] = QK_DF(0U);
    cfg->keymap[0][1][7] = QK_TG(3U);
    cfg->keymap[0][1][8] = QK_MT(0x02U, 0x0DU);
    cfg->keymap[0][1][9] = QK_MT(0x02U, 0x0EU);
    cfg->keymap[0][1][10] = QK_MT(0x02U, 0x0FU);
    cfg->keymap[0][1][11] = QK_MT(0x02U, 0x10U);
    cfg->keymap[0][1][12] = QK_MT(0x02U, 0x11U);
    cfg->keymap[0][4][0] = KC_LSHIFT;

    cfg->keymap[1][0][1] = 0x003AU;
    cfg->keymap[1][0][5] = KC_USER_RSVD_05;
    cfg->keymap[1][0][6] = KC_USER_MAC_MCTL;
    cfg->keymap[1][0][7] = KC_USER_MAC_LOCK;
    cfg->keymap[1][0][8] = KC_USER_MODE_TOG;
    cfg->keymap[1][0][9] = QK_BOOT;
    cfg->keymap[1][0][10] = KC_USER_BT_CH1;

    cfg->keymap[2][1][6] = QK_DF(0U);
    cfg->keymap[2][2][0] = 0x001DU;
    cfg->keymap[0][2][2] = QK_MT(0x01U, 0x06U);
    cfg->keymap[3][2][1] = 0x001EU;
}

static void test_keymap_latch_tap_rollover_and_specials(void) {
    mtkb60ble_nv_config_t cfg;
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS] = { 0 };
    uint8_t rm = 0U;
    uint16_t cm = 0U;
    uint8_t pr = 0U;
    uint8_t pc = 0U;

    init_test_cfg(&cfg);
    keymap_state_init(&st);

    mat[0] = (1U << 4U);
    keymap_process_matrix(&cfg, mat, 10UL, &st, &out);
    mat[0] = (1U << 4U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 20UL, &st, &out);
    assert(out.keys[0] == 0x3AU);

    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 30UL, &st, &out);
    assert(out.keys[0] == 0x3AU);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 40UL, &st, &out);
    assert(out.keys[0] == 0U);

    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 100UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 150UL, &st, &out);
    assert(out.keys[0] == 0x05U);
    assert(keymap_has_pending_work(&st));
    keymap_process_matrix(&cfg, mat, 170UL, &st, &out);
    assert(!keymap_has_pending_work(&st));
    assert(out.keys[0] == 0U);

    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 200UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 450UL, &st, &out);
    assert(out.mods == 0x02U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 460UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);

    cfg.qsid_21_magic = 0x80UL;
    mat[0] = (1U << 5U) | (1U << 6U) | (1U << 7U) | (1U << 8U) | (1U << 9U) | (1U << 10U) | (1U << 11U);
    keymap_process_matrix(&cfg, mat, 500UL, &st, &out);
    assert(out.nkro_active);
    assert(out.keys[0] == 0x01U && out.keys[5] == 0x01U);
    assert((out.nkro_bits[0] & (1U << 6U)) != 0U);
    assert((out.nkro_bits[1] & (1U << (12U & 7U))) != 0U);

    mat[0] = (1U << 13U) | (1U << 14U);
    keymap_process_matrix(&cfg, mat, 550UL, &st, &out);
    assert((out.nkro_bits[0x80U >> 3U] & (1U << (0x80U & 7U))) != 0U);
    assert((out.nkro_bits[0xA4U >> 3U] & (1U << (0xA4U & 7U))) != 0U);

    mat[0] = (1U << 4U);
    keymap_process_matrix(&cfg, mat, 600UL, &st, &out);
    mat[0] = (1U << 4U) | (1U << 5U);
    keymap_process_matrix(&cfg, mat, 610UL, &st, &out);
    assert(out.action_event == 0U && out.keys[0] == 0U && out.consumer_usage == 0U);

    mat[0] = (1U << 4U) | (1U << 6U);
    keymap_process_matrix(&cfg, mat, 620UL, &st, &out);
    assert(out.consumer_usage == 0x029FU);

    mat[0] = (1U << 4U) | (1U << 7U);
    keymap_process_matrix(&cfg, mat, 630UL, &st, &out);
    assert(out.mods == 0x09U && out.keys[0] == 0x14U);

    mat[0] = (1U << 4U) | (1U << 8U);
    keymap_process_matrix(&cfg, mat, 640UL, &st, &out);
    assert(out.action_event == KC_USER_MODE_TOG);

    mat[0] = (1U << 4U) | (1U << 9U) | (1U << 10U);
    keymap_process_matrix(&cfg, mat, 650UL, &st, &out);
    assert(out.action_event == QK_BOOT);

    memset(mat, 0, sizeof(mat));
    keymap_process_matrix(&cfg, mat, 660UL, &st, &out);
    assert(keymap_find_key_pos(&cfg, 0x001EU, &pr, &pc));
    assert(pr == 2U && pc == 1U);
    assert(!keymap_find_key_pos(&cfg, 0xDEADU, &pr, &pc));

    memset(mat, 0, sizeof(mat));
    mat[4] = (uint16_t)(1U << 7U);
    mat[1] = (uint16_t)(1U << 7U);
    assert(keymap_check_unlock_combo(mat));
    keymap_get_unlock_wake_masks(&rm, &cm);
    assert(rm == ((1U << SPACE_ROW) | (1U << KEY_U_ROW)));
    assert(cm == (SPACE_COLS_MASK | (1U << KEY_U_COL)));
}

static void drain_replay_sequence(
    const mtkb60ble_nv_config_t *cfg,
    const uint16_t mat[MATRIX_ROWS],
    uint32_t start_ms,
    keymap_state_t *st,
    uint8_t out_keys[16],
    uint8_t out_mods[16],
    uint8_t *out_len
) {
    keymap_output_t out;
    uint32_t t = start_ms;
    uint8_t guard = 0U;

    while (keymap_has_pending_work(st) && guard < 32U) {
        keymap_process_matrix(cfg, mat, t, st, &out);
        if (out.keys[0] != 0U && *out_len < 16U) {
            out_keys[*out_len] = out.keys[0];
            out_mods[*out_len] = out.mods;
            (*out_len)++;
        }
        t++;
        guard++;
    }
}

static void test_keymap_audit_regressions(void) {
    mtkb60ble_nv_config_t cfg;
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS] = { 0 };
    uint8_t seq_k[16];
    uint8_t seq_m[16];
    uint8_t seq_n;
    uint8_t i;

    init_test_cfg(&cfg);
    keymap_state_init(&st);

#if ENABLE_VIAL
    cfg.qsid_08_taphold_flags = 0x01U;
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 10UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 25UL, &st, &out);
    assert(out.keys[0] == 0x05U);
    keymap_process_matrix(&cfg, mat, 45UL, &st, &out);

    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 100UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[0] = (1U << 2U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 110UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 120UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == 0x04U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 130UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 131UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U && !keymap_has_pending_work(&st));

    seq_n = 0U;
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 200UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[0] = (1U << 2U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 210UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 215UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n] = out.keys[0];
        seq_m[seq_n++] = out.mods;
    }
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 220UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n] = out.keys[0];
        seq_m[seq_n++] = out.mods;
    }
    drain_replay_sequence(&cfg, mat, 221UL, &st, seq_k, seq_m, &seq_n);
    assert(seq_n == 2U);
    assert(seq_k[0] == 0x05U && seq_m[0] == 0U);
    assert(seq_k[1] == 0x04U && seq_m[1] == 0U);
#endif

    cfg.qsid_08_taphold_flags = 0x00U;
    seq_n = 0U;
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 300UL, &st, &out);
    mat[0] = (1U << 2U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 310UL, &st, &out);
    assert(out.keys[0] == 0U);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 320UL, &st, &out);
    assert(out.keys[0] == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 330UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n] = out.keys[0];
        seq_m[seq_n++] = out.mods;
    }
    drain_replay_sequence(&cfg, mat, 331UL, &st, seq_k, seq_m, &seq_n);
    assert(seq_n == 2U);
    assert(seq_k[0] == 0x05U && seq_m[0] == 0U);
    assert(seq_k[1] == 0x04U && seq_m[1] == 0U);

    seq_n = 0U;
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 350UL, &st, &out);
    mat[0] = (1U << 2U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 360UL, &st, &out);
    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 365UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n] = out.keys[0];
        seq_m[seq_n++] = out.mods;
    }
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 370UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n] = out.keys[0];
        seq_m[seq_n++] = out.mods;
    }
    drain_replay_sequence(&cfg, mat, 371UL, &st, seq_k, seq_m, &seq_n);
    assert(seq_n == 2U && seq_k[0] == 0x05U && seq_k[1] == 0x04U);

#if ENABLE_VIAL
    cfg.qsid_08_taphold_flags = 0x01U;
    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 400UL, &st, &out);
    assert(out.keys[0] == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 420UL, &st, &out);
    assert(out.keys[0] == 0x2CU);
    keymap_process_matrix(&cfg, mat, 440UL, &st, &out);

    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 500UL, &st, &out);
    mat[0] = (1U << 3U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 510UL, &st, &out);
    assert(out.keys[0] == 0U);
    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 520UL, &st, &out);
    assert(out.keys[0] == 0x3AU);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 530UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 531UL, &st, &out);
    assert(out.keys[0] == 0U);

    seq_n = 0U;
    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 550UL, &st, &out);
    mat[0] = (1U << 3U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 560UL, &st, &out);
    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 565UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n++] = out.keys[0];
    }
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 570UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n++] = out.keys[0];
    }
    drain_replay_sequence(&cfg, mat, 571UL, &st, seq_k, seq_m, &seq_n);
    assert(seq_n == 2U && seq_k[0] == 0x2CU && seq_k[1] == 0x04U);
#endif

    cfg.qsid_08_taphold_flags = 0x00U;
    seq_n = 0U;
    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 600UL, &st, &out);
    mat[0] = (1U << 3U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 610UL, &st, &out);
    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 620UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 630UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n++] = out.keys[0];
    }
    drain_replay_sequence(&cfg, mat, 631UL, &st, seq_k, seq_m, &seq_n);
    assert(seq_n == 2U && seq_k[0] == 0x2CU && seq_k[1] == 0x04U);

    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 640UL, &st, &out);
    mat[0] = (1U << 2U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 650UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 840UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == 0x04U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 850UL, &st, &out);

    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 900UL, &st, &out);
    mat[0] = (1U << 3U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 910UL, &st, &out);
    assert(out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 1100UL, &st, &out);
    assert(out.keys[0] == 0x3AU);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1110UL, &st, &out);

    mat[0] = (1U << 1U) | (1U << 4U);
    keymap_process_matrix(&cfg, mat, 1200UL, &st, &out);
    assert(out.keys[0] == 0x3AU);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1210UL, &st, &out);

    mat[0] = (1U << 12U);
    keymap_process_matrix(&cfg, mat, 1220UL, &st, &out);
    assert(out.keys[0] == KC_ESC);
    mat[4] = (1U << 0U);
    keymap_process_matrix(&cfg, mat, 1230UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == KC_GRAVE);
    cfg.qsid_01_grave_esc = 0x08U;
    keymap_process_matrix(&cfg, mat, 1240UL, &st, &out);
#if ENABLE_VIAL
    assert(out.mods == 0x02U && out.keys[0] == KC_ESC);
#else
    assert(out.mods == 0x02U && out.keys[0] == KC_GRAVE);
#endif
    cfg.qsid_01_grave_esc = 0U;
    memset(mat, 0, sizeof(mat));
    keymap_process_matrix(&cfg, mat, 1250UL, &st, &out);

    mat[1] = (1U << 0U);
    keymap_process_matrix(&cfg, mat, 1300UL, &st, &out);
    assert(out.mods == 0x01U && out.keys[0] == 0x04U);
    mat[1] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 1310UL, &st, &out);
    assert(out.system_usage == 0x0082U);
    mat[1] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 1320UL, &st, &out);
    assert(out.consumer_usage == 0x00E2U);
    mat[1] = (1U << 2U) | (1U << 3U);
    keymap_process_matrix(&cfg, mat, 1330UL, &st, &out);
    assert(out.consumer_usage == 0x02A0U);
    mat[1] = (1U << 4U);
    keymap_process_matrix(&cfg, mat, 1340UL, &st, &out);
    assert(out.mods == 0x0AU && out.keys[0] == 0x21U);

    mat[1] = (1U << 5U);
    keymap_process_matrix(&cfg, mat, 1400UL, &st, &out);
    mat[1] = 0U;
    mat[2] = (1U << 0U);
    keymap_process_matrix(&cfg, mat, 1410UL, &st, &out);
    assert(out.keys[0] == 0x001DU);
    mat[2] = 0U;
    mat[1] = (1U << 6U);
    keymap_process_matrix(&cfg, mat, 1420UL, &st, &out);
    mat[1] = (1U << 7U);
    keymap_process_matrix(&cfg, mat, 1430UL, &st, &out);
    mat[1] = 0U;
    mat[2] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 1440UL, &st, &out);
    assert(out.keys[0] == 0x001EU);
    keymap_state_reset_keys(&st);
    keymap_process_matrix(&cfg, mat, 1450UL, &st, &out);

    memset(mat, 0, sizeof(mat));
    for (i = 0U; i < 5U; ++i) {
        mat[1] = (uint16_t)(1U << (8U + i));
        keymap_process_matrix(&cfg, mat, 1500UL + ((uint32_t)i * 2UL), &st, &out);
        mat[1] = 0U;
        keymap_process_matrix(&cfg, mat, 1501UL + ((uint32_t)i * 2UL), &st, &out);
    }
    assert(out.keys[0] == 0x11U || out.keys[1] == 0x11U || out.keys[2] == 0x11U || out.keys[3] == 0x11U);

#if ENABLE_VIAL
    keymap_state_reset_keys(&st);
    cfg.qsid_08_taphold_flags = 0x08U;
    memset(mat, 0, sizeof(mat));
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 1600UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 1810UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1820UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0x05U);
    keymap_process_matrix(&cfg, mat, 1840UL, &st, &out);

    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 1850UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 2060UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 2070UL, &st, &out);
    assert(out.keys[0] == 0x2CU);
    keymap_process_matrix(&cfg, mat, 2090UL, &st, &out);

    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2100UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 2310UL, &st, &out);
    assert(out.mods == 0x02U);
    mat[0] = (1U << 2U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 2320UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == 0x04U);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2330UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 2340UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 2341UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U && !keymap_has_pending_work(&st));

    cfg.qsid_08_taphold_flags = 0x01U;
    keymap_state_reset_keys(&st);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2400UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[2] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2405UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[0] = (1U << 2U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 2410UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2420UL, &st, &out);
    assert(out.mods == 0x03U && out.keys[0] == 0x04U);
    mat[2] = 0U;
    keymap_process_matrix(&cfg, mat, 2430UL, &st, &out);
    assert(out.mods == 0x03U && out.keys[0] == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 2440UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 2441UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U && !keymap_has_pending_work(&st));
#else
    keymap_state_reset_keys(&st);
    cfg.qsid_07_tapping_term_ms = 50U;
    cfg.qsid_08_taphold_flags = 0x09U;
    cfg.qsid_22_permissive_hold = 1U;
    memset(mat, 0, sizeof(mat));
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 1600UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 1660UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 1810UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1820UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 1840UL, &st, &out);

    seq_n = 0U;
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 1900UL, &st, &out);
    mat[0] = (1U << 2U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 1910UL, &st, &out);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 1920UL, &st, &out);
    assert(out.mods == 0U && out.keys[0] == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1930UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n] = out.keys[0];
        seq_m[seq_n++] = out.mods;
    }
    drain_replay_sequence(&cfg, mat, 1931UL, &st, seq_k, seq_m, &seq_n);
    assert(seq_n == 2U && seq_k[0] == 0x05U && seq_m[0] == 0U && seq_k[1] == 0x04U && seq_m[1] == 0U);
    cfg.qsid_07_tapping_term_ms = NV_DEFAULT_TAP_TERM;
    cfg.qsid_22_permissive_hold = 0U;
#endif

    cfg.qsid_08_taphold_flags = 0x00U;
    seq_n = 0U;
    memset(mat, 0, sizeof(mat));
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2500UL, &st, &out);
    mat[2] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2505UL, &st, &out);
    mat[0] = (1U << 2U) | (1U << 1U);
    keymap_process_matrix(&cfg, mat, 2510UL, &st, &out);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2520UL, &st, &out);
    mat[2] = 0U;
    keymap_process_matrix(&cfg, mat, 2530UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 2540UL, &st, &out);
    if (out.keys[0] != 0U) {
        seq_k[seq_n] = out.keys[0];
        seq_m[seq_n++] = out.mods;
    }
    drain_replay_sequence(&cfg, mat, 2541UL, &st, seq_k, seq_m, &seq_n);
    assert(seq_n == 3U);
    assert(seq_k[0] == 0x05U && seq_m[0] == 0U);
    assert(seq_k[1] == 0x06U && seq_m[1] == 0U);
    assert(seq_k[2] == 0x04U && seq_m[2] == 0U);
}

static uint32_t s_test_raw_rx_count = 0UL;
static void on_test_raw_rx(const uint8_t buf[32]) {
    (void)buf;
    s_test_raw_rx_count++;
}

static bool bytes_contain(const uint8_t *hay, uint16_t hlen, const uint8_t *ndl, uint16_t nlen) {
    uint16_t i;

    if (nlen > hlen) {
        return false;
    }
    for (i = 0U; i <= (uint16_t)(hlen - nlen); ++i) {
        if (memcmp(hay + i, ndl, nlen) == 0) {
            return true;
        }
    }
    return false;
}

static void test_clock_and_usb_host_stubs(void) {
    static const uint8_t expected_sys_desc[] = {
        0x05U, 0x01U, 0x09U, 0x80U, 0xA1U, 0x01U,
        0x85U, 0x03U, 0x15U, 0x01U, 0x26U, 0xB7U, 0x00U,
        0x19U, 0x01U, 0x2AU, 0xB7U, 0x00U, 0x75U, 0x10U,
        0x95U, 0x01U, 0x81U, 0x00U, 0xC0U
    };
    static const uint8_t expected_nkro_max[] = {
        0x19U, 0x00U, 0x2AU, 167U, 0x00U, 0x15U, 0x00U, 0x25U, 0x01U, 0x95U, 168U
    };
    const uint8_t *desc = 0;
    uint16_t dlen;
    uint8_t buf[32];
    uint8_t pkt[32];

    clock_test_set_millis(100UL);
    clock_test_advance_ms(25UL);
    assert(millis() == 125UL);
    assert(clock_enter_usb_48mhz());
    assert(clock_sysclk_mhz() == 48UL);
    assert(clock_is_vos_scale3());
    clock_test_set_usb_fail(true);
    assert(!clock_enter_usb_48mhz());
    assert(clock_sysclk_mhz() == 16UL);
    assert(clock_is_vos_scale3());
    clock_test_set_usb_fail(false);
    clock_enter_ble_16mhz();
    assert(clock_sysclk_mhz() == 16UL);

    dlen = usb_desc_get_shared_report_desc(&desc);
    assert(desc != 0 && dlen > 0U);
    assert(bytes_contain(desc, dlen, expected_sys_desc, (uint16_t)sizeof(expected_sys_desc)));
    assert(bytes_contain(desc, dlen, expected_nkro_max, (uint16_t)sizeof(expected_nkro_max)));

    usb_stack_start();
    s_test_raw_rx_count = 0UL;
    usb_desc_set_raw_rx_cb(on_test_raw_rx);
    memset(pkt, 0x5AU, sizeof(pkt));
    tud_hid_set_report_cb(USB_ITF_RAW_HID, 0U, HID_REPORT_TYPE_FEATURE, pkt, 32U);
    assert(s_test_raw_rx_count == 0UL);
    tud_hid_set_report_cb(USB_ITF_RAW_HID, 0U, HID_REPORT_TYPE_OUTPUT, pkt, 32U);
    assert(s_test_raw_rx_count == 1UL);

    pkt[0] = 0x02U;
    tud_hid_set_report_cb(USB_ITF_SHARED_HID, 1U, HID_REPORT_TYPE_OUTPUT, pkt, 1U);
    assert(usb_desc_caps_led_on());
    memset(buf, 0xFF, sizeof(buf));
    assert(tud_hid_get_report_cb(USB_ITF_SHARED_HID, 1U, HID_REPORT_TYPE_OUTPUT, buf, 1U) == 1U);
    assert(buf[0] == 0x02U);
    assert(tud_hid_get_report_cb(USB_ITF_SHARED_HID, 2U, HID_REPORT_TYPE_INPUT, buf, 32U) == 22U);
    assert(buf[0] == 0U && buf[21] == 0U);
    assert(tud_hid_get_report_cb(USB_ITF_RAW_HID, 0U, HID_REPORT_TYPE_INPUT, buf, 32U) == 0U);

    tud_suspend_cb(true);
    assert(usb_desc_is_suspended() && usb_desc_remote_wakeup_en());
    usb_hid_test_set_mounted(false);
    assert(usb_desc_is_suspended());
    usb_hid_test_set_mounted(true);
    usb_hid_test_bus_reset();
    assert(!usb_desc_is_suspended());
    usb_hid_test_set_mounted(true);
    tud_suspend_cb(true);
    assert(usb_desc_is_suspended());
    tud_resume_cb();
    assert(!usb_desc_is_suspended() && !usb_desc_remote_wakeup_en());
    assert(!usb_desc_boot_protocol());
    usb_stack_stop();
    assert(clock_sysclk_mhz() == 16UL);
}

static void test_rtc_lpm_and_adc_batt(void) {
    adc_batt_state_t batt;
    bool arm_rtc = false;
    uint16_t sec = 0U;
    bool uw = false;
    uint8_t rm = 0U;
    uint16_t cm = 0U;
    uint16_t ms = 0U;

    assert(rtc_lpm_row_mask_to_exti(0x1FU) == 0x3EU);
    assert(rtc_lpm_row_mask_to_exti((uint8_t)((1U << SPACE_ROW) | (1U << KEY_U_ROW))) == ((1U << 5U) | (1U << 2U)));
    assert(rtc_lpm_calc_prediv_s(32000UL) == 249U);
    assert(rtc_lpm_calc_prediv_s(17000UL) == 132U);
    assert(rtc_lpm_calc_prediv_s(47000UL) == 366U);
    assert(rtc_lpm_calc_prediv_s(10000UL) == 249U);

    rtc_lpm_test_reset();
    rtc_lpm_init();
    assert(rtc_lpm_is_ready());
    assert(rtc_lpm_get_lsi_hz() == 32000UL);
    assert(rtc_lpm_calibrate_lsi() == 32000UL);

    assert(!rtc_lpm_needs_bdrst(0x0000UL));
    assert(!rtc_lpm_needs_bdrst(2UL << 8U));
    assert(rtc_lpm_needs_bdrst(1UL << 8U));
    assert(rtc_lpm_needs_bdrst(3UL << 8U));

    assert(rtc_lpm_calc_tim5_clk_hz(16000000UL, 0UL) == 16000000UL);
    assert(rtc_lpm_calc_tim5_clk_hz(48000000UL, 4UL) == 48000000UL);
    assert(rtc_lpm_calc_tim5_clk_hz(48000000UL, 5UL) == 24000000UL);
    assert(rtc_lpm_calc_tim5_clk_hz(48000000UL, 7UL) == 6000000UL);

    {
        uint32_t lsi_out = 31500UL;
        assert(rtc_lpm_calc_lsi_from_capture(16000000UL, 100UL, 4100UL, &lsi_out) && lsi_out == 32000UL);
        assert(rtc_lpm_calc_lsi_from_capture(48000000UL, 0xFFFFFF00UL, (uint32_t)(0xFFFFFF00UL + 12000UL), &lsi_out) && lsi_out == 32000UL);
        lsi_out = 31500UL;
        assert(!rtc_lpm_calc_lsi_from_capture(16000000UL, 100UL, 200UL, &lsi_out) && lsi_out == 31500UL);
        assert(!rtc_lpm_calc_lsi_from_capture(16000000UL, 50UL, 50UL, &lsi_out) && lsi_out == 31500UL);
    }

    assert(rtc_lpm_calc_stop_ms_reload(32000UL, 0U) == 1U);
    assert(rtc_lpm_calc_stop_ms_reload(32000UL, 1U) == 1U);
    assert(rtc_lpm_calc_stop_ms_reload(32000UL, 40U) == 79U);
    assert(rtc_lpm_calc_stop_ms_reload(47000UL, 65000U) == 0xFFFFU);

    {
        bool done_rtc = false;
        assert(rtc_lpm_path_a_next_remaining(10UL, 2U, WAKE_SRC_KEY, true, &done_rtc) == 10UL && !done_rtc);
        assert(rtc_lpm_path_a_next_remaining(10UL, 2U, WAKE_SRC_RTC, true, &done_rtc) == 8UL && !done_rtc);
        assert(rtc_lpm_path_a_next_remaining(2UL, 2U, WAKE_SRC_RTC, true, &done_rtc) == 0UL && done_rtc);
    }

    assert(rtc_lpm_calc_elapsed_ms(0x00241231UL, 0x000000UL, 249U, 0x00241231UL, 0x000001UL, 249U, 249U) == 1000UL);
    assert(rtc_lpm_calc_elapsed_ms(0x00241231UL, 0x235959UL, 124U, 0x00250101UL, 0x000000UL, 124U, 249U) == 1000UL);
    assert(rtc_lpm_calc_elapsed_ms(0x00240228UL, 0x000000UL, 249U, 0x00240301UL, 0x020000UL, 249U, 249U) == 180000000UL);
    assert(rtc_lpm_calc_elapsed_ms(0x00000101UL, 0x000000UL, 249U, 0x00000102UL, 0x020000UL, 249U, 249U) == 93600000UL);
    assert(rtc_lpm_calc_elapsed_ms(0x00241231UL, 0x000000UL, 100U, 0x00241231UL, 0x000000UL, 101U, 249U) == 0UL);
    assert(rtc_lpm_calc_elapsed_ms(0x00241301UL, 0x000000UL, 249U, 0x00241301UL, 0x000001UL, 249U, 249U) == 0UL);
    assert(rtc_lpm_stop_masked_needs_rtc(false, 300U, false) == false);
    assert(rtc_lpm_stop_masked_needs_rtc(true, 0U, false) == false);
    assert(rtc_lpm_stop_masked_needs_rtc(false, 0U, true) == true);
    assert(rtc_lpm_stop_masked_needs_rtc(true, 300U, false) == true);
    assert(rtc_lpm_path_a_route_pa10(true) && !rtc_lpm_path_a_route_pa10(false));
    assert(rtc_lpm_poll_recovery());
    assert(!rtc_lpm_can_enter_stop(true, false, 0x1FU));
    assert(rtc_lpm_can_enter_stop(true, true, 0x1FU));
    assert(rtc_lpm_can_enter_stop(false, false, 0x1FU));
    assert(!rtc_lpm_can_enter_stop(true, false, 0U));
    assert(rtc_lpm_can_enter_stop(false, false, 0U));
    assert(rtc_lpm_precheck_pins(false, true, 0x1FU, false) == WAKE_SRC_USB);
    assert(rtc_lpm_precheck_pins(true, false, 0x1FU, false) == WAKE_SRC_USB);
    assert(rtc_lpm_precheck_pins(true, true, 0x1FU, true) == WAKE_SRC_KEY);
    assert(rtc_lpm_precheck_pins(true, true, 0U, true) == WAKE_SRC_NONE);

    rtc_lpm_test_set_wake_result(WAKE_SRC_KEY);
    rtc_lpm_test_set_elapsed_ms(1234UL);
    assert(lpm_enter_stop(true, 300U, false) == WAKE_SRC_KEY);
    assert(rtc_lpm_get_last_elapsed_ms() == 1234UL && rtc_lpm_test_last_clock_restored());
    rtc_lpm_test_get_last_params(&arm_rtc, &sec, &uw, &rm, &cm, &ms);
    assert(arm_rtc && sec == 300U && !uw && rm == 0x1FU && cm == 0x7FFFU && ms == 0U);
    assert(!rtc_lpm_test_get_last_vbus_high());
    assert(lpm_enter_stop_masked_vbus(true, 10U, true, true, 0x0AU, 0x1234U) == WAKE_SRC_KEY);
    rtc_lpm_test_get_last_params(&arm_rtc, &sec, &uw, &rm, &cm, &ms);
    assert(arm_rtc && sec == 10U && uw && rm == 0x0AU && cm == 0x1234U && ms == 0U);
    assert(rtc_lpm_test_get_last_vbus_high());
    assert(lpm_enter_stop_ms(40U, 0x1BU, 0x7FFFU) == WAKE_SRC_KEY);
    rtc_lpm_test_get_last_params(&arm_rtc, &sec, &uw, &rm, &cm, &ms);
    assert(arm_rtc && ms == 40U && rm == 0x1BU && !rtc_lpm_test_get_last_vbus_high());
    assert(lpm_enter_stop_ms_vbus(40U, true, 0x1BU, 0x7FFFU) == WAKE_SRC_KEY);
    rtc_lpm_test_get_last_params(&arm_rtc, &sec, &uw, &rm, &cm, &ms);
    assert(arm_rtc && ms == 40U && rm == 0x1BU && rtc_lpm_test_get_last_vbus_high());

    clock_test_set_usb_fail(false);
    assert(clock_enter_usb_48mhz() && clock_sysclk_mhz() == 48UL);
    {
        uint32_t calls_before = rtc_lpm_test_get_stop_calls();
        rtc_lpm_test_set_precheck(false, true);
        assert(lpm_enter_stop(true, 300U, false) == WAKE_SRC_KEY);
        assert(rtc_lpm_test_get_stop_calls() == calls_before);
        assert(!rtc_lpm_test_last_clock_restored() && clock_sysclk_mhz() == 48UL);
        rtc_lpm_test_set_precheck(false, false);
    }
    assert(lpm_enter_usb_suspend_stop() == WAKE_SRC_KEY);
    assert(clock_sysclk_mhz() == 16UL && rtc_lpm_test_last_clock_restored());
    rtc_lpm_test_get_last_params(&arm_rtc, &sec, &uw, &rm, &cm, &ms);
    assert(!arm_rtc && ms == 0U && rm == 0x1FU && cm == 0x7FFFU && rtc_lpm_test_get_last_vbus_high());

    rtc_lpm_test_set_ready(false);
    assert(lpm_enter_stop_masked_vbus(true, 300U, false, false, 0U, 0U) == WAKE_SRC_NONE);
    assert(lpm_enter_stop(true, 300U, false) == WAKE_SRC_NONE);
    assert(lpm_enter_stop(false, 0U, false) == WAKE_SRC_KEY);
    assert(lpm_enter_stop(true, 300U, true) == WAKE_SRC_NONE);
    rtc_lpm_test_set_precheck(true, false);
    assert(lpm_enter_stop(true, 300U, true) == WAKE_SRC_USB);
    rtc_lpm_test_set_precheck(false, false);
    assert(lpm_enter_stop_ms(40U, 0x1FU, 0x7FFFU) == WAKE_SRC_NONE);
    assert(lpm_enter_stop_ms(40U, 0U, 0U) == WAKE_SRC_NONE);
    rtc_lpm_test_set_ready(true);

    assert(adc_batt_vdda_to_level(3300U, BATT_PCT_OK) == BATT_PCT_OK);
    assert(adc_batt_vdda_to_level(3100U, BATT_PCT_OK) == BATT_PCT_LOW);
    assert(adc_batt_vdda_to_level(2900U, BATT_PCT_LOW) == BATT_PCT_CRIT);
    assert(adc_batt_vdda_to_level_cfg(2989U, BATT_PCT_CRIT, 3120U, 2950U) == BATT_PCT_CRIT);
    assert(adc_batt_vdda_to_level_cfg(2990U, BATT_PCT_CRIT, 3120U, 2950U) == BATT_PCT_LOW);
    assert(adc_batt_vdda_to_level_cfg(3130U, BATT_PCT_CRIT, 3120U, 2950U) == BATT_PCT_LOW);
    assert(adc_batt_vdda_to_level_cfg(3160U, BATT_PCT_CRIT, 3120U, 2950U) == BATT_PCT_OK);

    adc_batt_init(&batt);
    assert(batt.pct == 100U && batt.vdda_mv == 3300U && !batt.coulomb_calibrated);
    assert(adc_batt_calc_vdda_mv(1527U, 1527U) == 3300U);
    assert(adc_batt_calc_vdda_mv(0U, 1527U) == 3300U);
    assert(adc_batt_calc_vdda_mv(5000U, 1527U) == 1800U);
    assert(adc_batt_calc_vdda_mv(1000U, 1527U) == 3600U);

    adc_batt_apply_sample(&batt, 1650U, 1527U);
    assert(batt.pct == 100U);
    adc_batt_apply_sample(&batt, 1650U, 1527U);
    assert(batt.pct == 100U);
    adc_batt_apply_sample(&batt, 1650U, 1527U);
    assert(batt.pct == 15U);

    adc_batt_apply_sample(&batt, 1605U, 1527U);
    assert(batt.pct == 15U);
    adc_batt_apply_sample(&batt, 1570U, 1527U);
    assert(batt.pct == 100U);

    adc_batt_test_set_hw_raw(1750U, 1527U);
    adc_batt_sample_hw(&batt);
    adc_batt_sample_hw(&batt);
    adc_batt_sample_hw(&batt);
    assert(batt.pct == 5U);

    adc_batt_apply_sample(&batt, 1527U, 1527U);
    assert(batt.pct == 100U);
    adc_batt_accumulate_state(&batt, BATT_TIER_ACTIVE, 1800000UL);
    assert(batt.pct == 100U);

    adc_batt_configure_coulomb(&batt, 1000U, 0U, 500U, 50U, 200U, 0U, 3000U);
    assert(!batt.coulomb_calibrated && batt.low_mv == BATT_LOW_MV_DEFAULT && batt.crit_mv == BATT_CRIT_MV_DEFAULT);

    adc_batt_configure_coulomb(&batt, 1000U, 10000U, 500U, 50U, 200U, 3120U, 2950U);
    adc_batt_accumulate_state(&batt, BATT_TIER_ACTIVE, 180000000UL);
    assert(batt.pct == 50U);
    adc_batt_apply_sample(&batt, 1650U, 1527U);
    adc_batt_apply_sample(&batt, 1650U, 1527U);
    adc_batt_apply_sample(&batt, 1650U, 1527U);
    assert(batt.pct == 15U);
    adc_batt_apply_sample(&batt, 1527U, 1527U);
    adc_batt_record_usb_charge(&batt, BATT_FULL_CHARGE_MS);
    assert(batt.pct == 100U);

    adc_batt_accumulate_state(&batt, BATT_TIER_ACTIVE, 180000000UL);
    assert(batt.pct == 50U && batt.usb_charge_ms == 0UL);
    adc_batt_record_usb_charge(&batt, 1UL);
    assert(batt.pct == 50U && batt.usb_charge_ms == 1UL);
    {
        uint64_t used_before = batt.used_uams;

        adc_batt_accumulate_state(&batt, BATT_TIER_USB_SUSPEND, 600000UL);
        assert(batt.used_uams == used_before && batt.usb_charge_ms == 1UL);
    }
    adc_batt_record_usb_charge(&batt, BATT_FULL_CHARGE_MS / 2UL);
    adc_batt_record_usb_charge(&batt, 0UL);
    assert(batt.usb_charge_ms == 0UL);
    adc_batt_record_usb_charge(&batt, 0xFFFFFF00UL);
    assert(batt.pct == 100U && batt.usb_charge_ms == BATT_FULL_CHARGE_MS);
    adc_batt_accumulate_state(&batt, BATT_TIER_ACTIVE, 3600000000UL);
    assert(batt.used_uams == (uint64_t)batt.capacity_mah * 3600000000ULL && batt.pct == BATT_PCT_CRIT);
}

enum {
    MOCK_EV_FLUSH_OUT = 1U,
    MOCK_EV_FLUSH_UART = 2U,
    MOCK_EV_DELAY = 3U,
    MOCK_EV_WK_SLEEP = 4U,
    MOCK_EV_WK_HIGH = 5U,
    MOCK_EV_ALL_KEYS_UP = 6U,
    MOCK_EV_REMOTE_WAKE = 7U,
    MOCK_EV_RECAL_LSI = 8U,
    MOCK_EV_BATT_TX = 9U,
    MOCK_EV_USB_START = 10U,
    MOCK_EV_USB_STOP = 11U,
    MOCK_EV_USB_CLK_48 = 12U,
    MOCK_EV_USB_CLK_16 = 13U
};

static uint8_t s_ps_log[64];
static uint8_t s_ps_log_n = 0U;
static bool s_ps_mock_usb_clk = false;
static bool s_ps_mock_usb_running = false;
static bool s_ps_mock_unlock = false;
static uint32_t s_ps_mock_wake_seq[8];
static uint8_t s_ps_mock_wake_idx = 0U;
static uint8_t s_ps_mock_wake_len = 0U;
static bool s_ps_mock_vbus_debounced = true;
static uint32_t s_ps_mock_elapsed_seq[8];
static uint8_t s_ps_mock_elapsed_idx = 0U;
static uint8_t s_ps_mock_elapsed_len = 0U;
static uint32_t s_ps_last_elapsed = 0UL;
static uint32_t s_ps_coulomb_ms[4];
static uint32_t s_ps_last_stop_rm = 0U;
static uint16_t s_ps_last_stop_sec = 0U;
static uint16_t s_ps_last_stop_ms = 0U;
static bool s_ps_last_stop_rtc = false;
static bool s_ps_last_stop_vbus_high = false;
static uint16_t s_ps_stop_secs[8];
static uint8_t s_ps_stop_secs_n = 0U;
static uint32_t s_ps_last_delay_ms = 0UL;

static void ps_log_push(uint8_t ev) {
    if (s_ps_log_n < 64U) {
        s_ps_log[s_ps_log_n++] = ev;
    }
}

static bool ps_set_usb_clk(bool usb_48mhz) {
    s_ps_mock_usb_clk = usb_48mhz;
    ps_log_push(usb_48mhz ? MOCK_EV_USB_CLK_48 : MOCK_EV_USB_CLK_16);
    return true;
}

static void ps_usb_start(void) {
    s_ps_mock_usb_running = true;
    ps_log_push(MOCK_EV_USB_START);
}

static void ps_usb_stop(void) {
    s_ps_mock_usb_running = false;
    ps_log_push(MOCK_EV_USB_STOP);
}

static void ps_usb_remote_wake(void) {
    ps_log_push(MOCK_EV_REMOTE_WAKE);
}

static void ps_set_wk_pin(bool high) {
    if (high) {
        ps_log_push(MOCK_EV_WK_HIGH);
    }
}

static void ps_sleep_wk_pin(uint32_t pulse_ms) {
    (void)pulse_ms;
    ps_log_push(MOCK_EV_WK_SLEEP);
}

static void ps_flush_uart_tx(void) {
    ps_log_push(MOCK_EV_FLUSH_UART);
}

static void ps_delay_ms(uint32_t ms) {
    s_ps_last_delay_ms = ms;
    ps_log_push(MOCK_EV_DELAY);
}

static void ps_flush_outgoing(bool was_usb) {
    (void)was_usb;
    ps_log_push(MOCK_EV_FLUSH_OUT);
}

static void ps_send_all_keys_up(bool is_usb) {
    (void)is_usb;
    ps_log_push(MOCK_EV_ALL_KEYS_UP);
}

static void ps_send_battery(void) {
    ps_log_push(MOCK_EV_BATT_TX);
}

static uint32_t ps_next_wake(void) {
    if (s_ps_mock_elapsed_idx < s_ps_mock_elapsed_len) {
        s_ps_last_elapsed = s_ps_mock_elapsed_seq[s_ps_mock_elapsed_idx++];
    } else {
        s_ps_last_elapsed = 0UL;
    }
    s_ps_mock_usb_clk = false;
    if (s_ps_mock_wake_idx < s_ps_mock_wake_len) {
        return s_ps_mock_wake_seq[s_ps_mock_wake_idx++];
    }
    return WAKE_SRC_KEY;
}

static uint32_t ps_get_elapsed_ms(void) {
    return s_ps_last_elapsed;
}

static bool ps_read_vbus_debounced(void) {
    return s_ps_mock_vbus_debounced;
}

static void ps_acc_coulomb(uint8_t tier, uint32_t dt_ms) {
    if (tier < 4U) {
        s_ps_coulomb_ms[tier] += dt_ms;
    }
}

static uint32_t ps_stop_masked(bool arm_rtc, uint16_t sec, bool uart_wake, bool vbus_high, uint8_t rm, uint16_t cm) {
    (void)uart_wake;
    (void)cm;
    s_ps_last_stop_rtc = arm_rtc;
    s_ps_last_stop_sec = sec;
    s_ps_last_stop_vbus_high = vbus_high;
    s_ps_last_stop_rm = rm;
    s_ps_last_stop_ms = 0U;
    if (s_ps_stop_secs_n < 8U) {
        s_ps_stop_secs[s_ps_stop_secs_n++] = sec;
    }
    return ps_next_wake();
}

static uint32_t ps_stop_ms(uint16_t ms, bool vbus_high, uint8_t rm, uint16_t cm) {
    (void)cm;
    s_ps_last_stop_rtc = true;
    s_ps_last_stop_vbus_high = vbus_high;
    s_ps_last_stop_ms = ms;
    s_ps_last_stop_rm = rm;
    return ps_next_wake();
}

static uint32_t ps_stop_usb_suspend(void) {
    return ps_next_wake();
}

static uint32_t ps_recal_lsi(void) {
    ps_log_push(MOCK_EV_RECAL_LSI);
    return 32000UL;
}

static bool ps_check_unlock(uint32_t debounce_ms) {
    (void)debounce_ms;
    return s_ps_mock_unlock;
}

static void ps_ble_reconn(void) {
}

static bool log_has_subseq(const uint8_t *seq, uint8_t n) {
    uint8_t i;
    uint8_t matched = 0U;

    for (i = 0U; i < s_ps_log_n && matched < n; ++i) {
        if (s_ps_log[i] == seq[matched]) {
            matched++;
        }
    }
    return matched == n;
}

static bool log_contains(uint8_t ev) {
    uint8_t i;

    for (i = 0U; i < s_ps_log_n; ++i) {
        if (s_ps_log[i] == ev) {
            return true;
        }
    }
    return false;
}

static const power_save_ops_t s_ps_test_ops = {
    .set_usb_clock = ps_set_usb_clk,
    .usb_start = ps_usb_start,
    .usb_stop = ps_usb_stop,
    .usb_remote_wakeup = ps_usb_remote_wake,
    .set_wk_pin = ps_set_wk_pin,
    .sleep_wk_pin = ps_sleep_wk_pin,
    .flush_uart_tx = ps_flush_uart_tx,
    .delay_ms_fn = ps_delay_ms,
    .flush_outgoing_reports = ps_flush_outgoing,
    .send_all_keys_up = ps_send_all_keys_up,
    .send_battery = ps_send_battery,
    .stop_masked = ps_stop_masked,
    .stop_ms = ps_stop_ms,
    .stop_usb_suspend = ps_stop_usb_suspend,
    .get_last_stop_elapsed_ms = ps_get_elapsed_ms,
    .read_vbus_debounced = ps_read_vbus_debounced,
    .recalibrate_lsi = ps_recal_lsi,
    .check_unlock_combo = ps_check_unlock,
    .on_ble_reconnect_start = ps_ble_reconn,
    .accumulate_coulomb = ps_acc_coulomb
};

static void test_power_save_6states_and_scenarios(void) {
    const power_save_ops_t ops = s_ps_test_ops;
    static const uint8_t lock_seq[] = {
        MOCK_EV_FLUSH_OUT, MOCK_EV_FLUSH_UART, MOCK_EV_DELAY, MOCK_EV_WK_SLEEP
    };
    static const uint8_t usb_wake_clk_seq[] = {
        MOCK_EV_USB_CLK_48, MOCK_EV_REMOTE_WAKE
    };
    power_save_cfg_t cfg = { 50U, 0U, 300U, 20U, false };
    power_save_ctx_t ctx;
    power_save_inputs_t in;
    power_save_tick_out_t out;
    uint32_t t;

    s_ps_log_n = 0U;
    s_ps_mock_usb_clk = false;
    s_ps_mock_vbus_debounced = true;
    s_ps_mock_elapsed_idx = 0U;
    s_ps_mock_elapsed_len = 0U;
    memset(s_ps_coulomb_ms, 0, sizeof(s_ps_coulomb_ms));
    s_ps_mock_usb_running = false;
    power_save_init(&ctx, &cfg, true, 0UL, &ops);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.active_is_usb && s_ps_mock_usb_clk && s_ps_mock_usb_running);
    assert(!ctx.wk_pin_high);

    s_ps_log_n = 0U;
    power_save_toggle_manual(&ctx, &cfg, &ops);
    assert(ctx.override == TRANSPORT_FORCE_BLE && !ctx.active_is_usb && ctx.wk_pin_high);
    assert(s_ps_mock_usb_clk && s_ps_mock_usb_running);
    assert(log_contains(MOCK_EV_FLUSH_OUT) && log_contains(MOCK_EV_WK_HIGH) && log_contains(MOCK_EV_BATT_TX));

    s_ps_log_n = 0U;
    memset(&in, 0, sizeof(in));
    in.now_ms = 100UL;
    in.vbus_present = true;
    in.usb_suspended = true;
    in.usb_remote_wakeup_en = true;
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(!s_ps_mock_usb_clk && ctx.wk_pin_high && !out.trigger_remote_wakeup);
    s_ps_last_stop_vbus_high = false;
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 200UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(s_ps_last_stop_vbus_high && !out.trigger_remote_wakeup && !log_contains(MOCK_EV_REMOTE_WAKE));

    s_ps_log_n = 0U;
    s_ps_last_stop_vbus_high = false;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_seq[1] = WAKE_SRC_USB;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 2U;
    in.now_ms = 300UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(s_ps_last_stop_vbus_high && ctx.deep_sleep_count == 1UL);
    assert(ctx.wk_pin_high && ctx.ble_reconnecting && out.enter_ble_reconnecting);
    assert(log_contains(MOCK_EV_RECAL_LSI) && log_contains(MOCK_EV_WK_HIGH));
    assert(!log_contains(MOCK_EV_REMOTE_WAKE));
    power_save_set_ble_reconnecting(&ctx, false);

    in.any_key_held = true;
    in.active_row_mask = 0x01U;
    in.matrix_changed = true;
    in.now_ms = 350UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    in.matrix_changed = false;
    in.now_ms = 600400UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.stuck_key_active && ctx.stuck_row_mask == 0x01U);
    s_ps_last_stop_vbus_high = false;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 600500UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(s_ps_last_stop_vbus_high && s_ps_last_stop_ms == STUCK_ROW_POLL_MS);
    in.any_key_held = false;
    in.active_row_mask = 0U;
    in.now_ms = 600600UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);

    in.usb_suspended = false;
    in.now_ms = 600700UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    power_save_toggle_manual(&ctx, &cfg, &ops);
    assert(ctx.override == TRANSPORT_AUTO && ctx.active_is_usb && !ctx.wk_pin_high);

    in.usb_suspended = true;
    in.usb_remote_wakeup_en = false;
    in.any_key_held = true;
    in.now_ms = 600790UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && !out.trigger_remote_wakeup && !s_ps_mock_usb_clk);

    s_ps_log_n = 0U;
    in.usb_remote_wakeup_en = true;
    in.now_ms = 600795UL;
    assert(!power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(out.trigger_remote_wakeup && ctx.state == PWR_STATE_USB_ACTIVE && s_ps_mock_usb_clk);
    assert(log_has_subseq(usb_wake_clk_seq, (uint8_t)sizeof(usb_wake_clk_seq)));

    in.usb_suspended = false;
    in.any_key_held = false;
    in.now_ms = 600798UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    in.usb_suspended = true;
    in.usb_remote_wakeup_en = false;
    in.any_key_held = true;
    in.now_ms = 600799UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && !s_ps_mock_usb_clk);

    s_ps_log_n = 0U;
    in.any_key_held = false;
    in.usb_remote_wakeup_en = true;
    in.now_ms = 600800UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(out.trigger_remote_wakeup && ctx.state == PWR_STATE_USB_ACTIVE && s_ps_mock_usb_clk);
    assert(log_has_subseq(usb_wake_clk_seq, (uint8_t)sizeof(usb_wake_clk_seq)));

    in.usb_suspended = false;
    in.now_ms = 600810UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    in.usb_suspended = true;
    in.usb_remote_wakeup_en = false;
    in.any_key_held = true;
    in.now_ms = 600820UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED);
    in.vbus_present = false;
    in.usb_suspended = false;
    in.any_key_held = false;
    in.now_ms = 600830UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && !ctx.active_is_usb && !ctx.usb_started && !ctx.usb_clock_48m && ctx.wk_pin_high);

    in.vbus_present = true;
    in.now_ms = 600840UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    power_save_toggle_manual(&ctx, &cfg, &ops);
    s_ps_log_n = 0U;
    power_save_enter_soft_lock(&ctx, &ops);
    assert(ctx.state == PWR_STATE_SOFT_LOCK && !ctx.wk_pin_high && ctx.soft_lock_count == 1UL);
    assert(log_has_subseq(lock_seq, (uint8_t)sizeof(lock_seq)));
    assert(s_ps_mock_usb_running);

    memset(&in, 0, sizeof(in));
    in.now_ms = 600900UL;
    in.vbus_present = false;
    s_ps_mock_unlock = false;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_SOFT_LOCK && !s_ps_mock_usb_running);
    power_save_set_override(&ctx, &cfg, TRANSPORT_FORCE_USB, &ops);
    assert(ctx.state == PWR_STATE_SOFT_LOCK && ctx.override == TRANSPORT_FORCE_USB);
    power_save_set_override(&ctx, &cfg, TRANSPORT_AUTO, &ops);

    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 601000UL;
    assert(!power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.state == PWR_STATE_SOFT_LOCK && ctx.unlock_window_active && ctx.spurious_wake_count == 0UL);

    in.crushed_unlock_row = true;
    in.now_ms = 601500UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.soft_lock_consec_crushed == 1U && ctx.unlock_window_active);

    s_ps_stop_secs_n = 0U;
    in.now_ms = 602000UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    for (t = 0UL; t < 4UL; ++t) {
        s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
        s_ps_mock_wake_idx = 0U;
        s_ps_mock_wake_len = 1U;
        in.now_ms = 602100UL + (t * 100UL);
        (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
        assert(s_ps_last_stop_rm == 0U && s_ps_last_stop_rtc);
    }
    assert(s_ps_stop_secs[0] == 2U && s_ps_stop_secs[1] == 4U && s_ps_stop_secs[2] == 8U);
    assert(s_ps_stop_secs[3] == 16U && s_ps_stop_secs[4] == 30U);

    in.crushed_unlock_row = false;
    s_ps_mock_unlock = true;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.any_key_held = true;
    in.now_ms = 602500UL;
    in.unlock_combo_now = true;
    assert(!power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.state == PWR_STATE_SOFT_LOCK && ctx.unlock_hold_active);
    for (t = 602505UL; t < 605520UL; t += 5UL) {
        in.now_ms = t;
        assert(!power_save_tick(&ctx, &cfg, &in, &ops, &out));
        assert(ctx.state == PWR_STATE_SOFT_LOCK);
    }
    in.now_ms = 605520UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && ctx.soft_lock_swallow_until_release);
    in.unlock_combo_now = false;
    in.any_key_held = false;
    in.now_ms = 605525UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(!ctx.soft_lock_swallow_until_release);

    power_save_enter_soft_lock(&ctx, &ops);
    assert(ctx.state == PWR_STATE_SOFT_LOCK);
    s_ps_mock_wake_seq[0] = WAKE_SRC_USB;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 605800UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_vbus_present && out.woke_from_stop && !ctx.soft_lock_swallow_until_release);

    in.vbus_present = false;
    in.now_ms = 605850UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    power_save_enter_soft_lock(&ctx, &ops);
    assert(ctx.state == PWR_STATE_SOFT_LOCK);
    in.vbus_present = true;
    in.now_ms = 605900UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.state == PWR_STATE_USB_ACTIVE && out.woke_from_stop && !ctx.soft_lock_swallow_until_release);

    power_save_init(&ctx, &cfg, true, 0UL, &ops);
    power_save_set_override(&ctx, &cfg, TRANSPORT_FORCE_USB, &ops);
    memset(&in, 0, sizeof(in));
    in.vbus_present = false;
    in.now_ms = 2000UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.override == TRANSPORT_AUTO && ctx.state == PWR_STATE_BLE_ACTIVE && ctx.wk_pin_high);

    for (t = 2500UL; t <= 14500UL; t += 500UL) {
        in.now_ms = t;
        in.non_matrix_keep_awake = true;
        in.forward_progress = true;
        (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
        assert(!out.clear_stale_predicates && ctx.forced_sleep_count == 0UL);
    }
    assert(ctx.forced_sleep_count == 0UL);

    s_ps_log_n = 0U;
    in.forward_progress = false;
    in.now_ms = 14600UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.forced_sleep_count == 0UL);
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 19600UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(out.clear_stale_predicates && ctx.forced_sleep_count == 1UL);
    assert(log_contains(MOCK_EV_ALL_KEYS_UP));

    s_ps_log_n = 0U;
    s_ps_last_delay_ms = 0UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_seq[1] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 2U;
    in.non_matrix_keep_awake = false;
    in.now_ms = 20000UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    {
        static const uint8_t t2_sleep_seq[] = {
            MOCK_EV_FLUSH_UART, MOCK_EV_DELAY, MOCK_EV_WK_SLEEP
        };
        assert(s_ps_last_delay_ms == 20UL);
        assert(log_has_subseq(t2_sleep_seq, (uint8_t)sizeof(t2_sleep_seq)));
    }
    assert(ctx.deep_sleep_count == 1UL && out.enter_ble_reconnecting && ctx.ble_reconnecting);
    assert(log_contains(MOCK_EV_RECAL_LSI) && ctx.wk_pin_high);
    power_save_set_ble_reconnecting(&ctx, false);
    assert(!ctx.ble_reconnecting);

    memset(&in, 0, sizeof(in));
    in.vbus_present = false;
    in.any_key_held = true;
    in.active_row_mask = 0x04U;
    in.matrix_changed = true;
    in.now_ms = 30000UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);

    in.matrix_changed = false;
    in.now_ms = 330000UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(!ctx.stuck_key_active && !out.release_stuck_keys && ctx.stuck_release_count == 0UL);

    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 630000UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(out.release_stuck_keys && ctx.stuck_key_active && ctx.stuck_release_count == 1UL);
    assert(ctx.stuck_row_mask == 0x04U);
    assert(s_ps_last_stop_ms == STUCK_ROW_POLL_MS && s_ps_last_stop_rm == (0x1FU & ~0x04U));

    in.any_key_held = false;
    in.active_row_mask = 0U;
    in.now_ms = 630100UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(!ctx.stuck_key_active && ctx.stuck_row_mask == 0U);
}

static void hold_soft_lock_ticks(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    power_save_inputs_t *in,
    const power_save_ops_t *ops,
    power_save_tick_out_t *out,
    uint32_t from_ms,
    uint32_t to_ms
) {
    uint32_t ms;

    for (ms = from_ms; ms < to_ms; ms += 5UL) {
        in->now_ms = ms;
        assert(!power_save_tick(ctx, cfg, in, ops, out));
        assert(ctx->state == PWR_STATE_SOFT_LOCK);
    }
    in->now_ms = to_ms;
    assert(power_save_tick(ctx, cfg, in, ops, out));
    assert(ctx->state != PWR_STATE_SOFT_LOCK);
}

static void test_power_save_wp03_regressions(void) {
    const power_save_ops_t ops = s_ps_test_ops;
    power_save_cfg_t cfg = { 50U, 0U, 300U, 20U, false };
    power_save_ctx_t ctx;
    power_save_inputs_t in;
    power_save_tick_out_t out;
    uint32_t t;

    s_ps_mock_vbus_debounced = true;
    s_ps_mock_elapsed_idx = 0U;
    s_ps_mock_elapsed_len = 0U;

    power_save_init(&ctx, &cfg, true, 0UL, &ops);
    power_save_toggle_manual(&ctx, &cfg, &ops);
    memset(&in, 0, sizeof(in));
    in.vbus_present = true;
    in.usb_suspended = true;
    in.any_key_held = true;
    in.now_ms = 10UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    power_save_set_override(&ctx, &cfg, TRANSPORT_AUTO, &ops);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && !ctx.usb_clock_48m && !s_ps_mock_usb_clk);

    in.any_key_held = false;
    in.usb_remote_wakeup_en = true;
    in.now_ms = 200UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_clock_48m && ctx.remote_wake_pending);
    in.now_ms = 249UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_clock_48m);
    in.now_ms = 250UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && !ctx.usb_clock_48m && !s_ps_mock_usb_clk && !ctx.remote_wake_pending);

    s_ps_log_n = 0U;
    in.usb_remote_wakeup_en = false;
    in.non_matrix_keep_awake = true;
    in.forward_progress = false;
    in.now_ms = 300UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.forced_sleep_count == 0UL);
    s_ps_mock_wake_seq[0] = WAKE_SRC_NONE;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 5300UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.forced_sleep_count == 1UL && out.clear_stale_predicates && log_contains(MOCK_EV_ALL_KEYS_UP));

    power_save_init(&ctx, &cfg, false, 0UL, &ops);
    power_save_enter_soft_lock(&ctx, &ops);
    memset(&in, 0, sizeof(in));
    in.vbus_present = false;
    in.now_ms = 6000UL;
    s_ps_mock_vbus_debounced = false;
    s_ps_mock_wake_seq[0] = WAKE_SRC_USB;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    assert(!power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.state == PWR_STATE_SOFT_LOCK && ctx.spurious_wake_count == 1UL && !ctx.usb_vbus_present);

    power_save_init(&ctx, &cfg, false, 0UL, &ops);
    s_ps_log_n = 0U;
    s_ps_mock_vbus_debounced = false;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_seq[1] = WAKE_SRC_USB;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 2U;
    memset(&in, 0, sizeof(in));
    in.vbus_present = false;
    in.now_ms = 100UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.spurious_wake_count == 1UL && ctx.wk_pin_high && ctx.ble_reconnecting && out.enter_ble_reconnecting);
    assert(log_contains(MOCK_EV_RECAL_LSI));

    power_save_init(&ctx, &cfg, false, 0UL, &ops);
    s_ps_mock_vbus_debounced = true;
    s_ps_mock_wake_seq[0] = WAKE_SRC_USB;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 100UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    in.vbus_present = true;
    in.now_ms = 110UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_clock_48m);

    power_save_init(&ctx, &cfg, false, 0UL, &ops);
    s_ps_mock_vbus_debounced = true;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_seq[1] = WAKE_SRC_USB;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 2U;
    in.vbus_present = false;
    in.now_ms = 200UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(!ctx.wk_pin_high && !ctx.ble_reconnecting);
    in.vbus_present = true;
    in.now_ms = 210UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_clock_48m);

    power_save_init(&ctx, &cfg, false, 10000UL, &ops);
    memset(&in, 0, sizeof(in));
    in.vbus_present = false;
    in.any_key_held = true;
    in.matrix_bits[2] = 0x0001U;
    in.matrix_changed = true;
    in.now_ms = 10000UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    for (t = 20000UL; t < 610000UL; t += 10000UL) {
        in.matrix_bits[0] = 0x0002U;
        in.matrix_changed = true;
        in.now_ms = t;
        (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
        in.matrix_bits[0] = 0U;
        in.matrix_changed = true;
        in.now_ms = t + 50UL;
        (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
        assert(!ctx.stuck_key_active);
    }
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.matrix_changed = false;
    in.now_ms = 610000UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(out.release_stuck_keys && ctx.stuck_key_active && ctx.stuck_row_mask == 0x04U && ctx.stuck_release_count == 1UL);

    in.matrix_bits[0] = 0x0004U;
    in.matrix_changed = true;
    in.now_ms = 610050UL;
    assert(!power_save_tick(&ctx, &cfg, &in, &ops, &out));
    in.matrix_bits[0] = 0U;
    in.matrix_changed = false;
    in.non_matrix_keep_awake = true;
    in.now_ms = 610100UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 615100UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(out.clear_stale_predicates && ctx.forced_sleep_count == 1UL);

    power_save_init(&ctx, &cfg, false, 700000UL, &ops);
    s_ps_log_n = 0U;
    memset(&in, 0, sizeof(in));
    in.vbus_present = false;
    in.any_key_held = true;
    in.active_row_mask = 0xE0U;
    in.non_matrix_keep_awake = true;
    in.now_ms = 700000UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    in.now_ms = 1400000UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.stuck_release_count == 0UL && ctx.stop_count == 0UL && ctx.forced_sleep_count == 0UL && !log_contains(MOCK_EV_ALL_KEYS_UP));

    power_save_init(&ctx, &cfg, false, 10000UL, &ops);
    s_ps_log_n = 0U;
    memset(&in, 0, sizeof(in));
    in.vbus_present = false;
    in.any_key_held = true;
    in.matrix_bits[2] = 0x0001U;
    in.now_ms = 10000UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    in.matrix_bits[0] = 0x0002U;
    in.now_ms = 609900UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    in.now_ms = 610050UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(!out.release_stuck_keys && !ctx.stuck_key_active && ctx.stuck_release_count == 0UL && !log_contains(MOCK_EV_ALL_KEYS_UP));
    in.matrix_bits[0] = 0U;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 610100UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(out.release_stuck_keys && ctx.stuck_key_active && ctx.stuck_row_mask == 0x04U && ctx.stuck_release_count == 1UL);

    power_save_init(&ctx, &cfg, true, 0UL, &ops);
    s_ps_log_n = 0U;
    memset(&in, 0, sizeof(in));
    in.vbus_present = true;
    in.usb_suspended = true;
    in.usb_remote_wakeup_en = true;
    in.any_key_held = true;
    in.now_ms = 10UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(out.trigger_remote_wakeup);
    {
        uint32_t rw_count = 0UL;
        uint8_t k;

        for (t = 60UL; t <= 1000UL; t += 50UL) {
            in.now_ms = t;
            (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
            assert(!out.trigger_remote_wakeup);
        }
        for (k = 0U; k < s_ps_log_n; ++k) {
            if (s_ps_log[k] == MOCK_EV_REMOTE_WAKE) {
                rw_count++;
            }
        }
        assert(rw_count == 1UL);
    }
    in.any_key_held = false;
    in.now_ms = 1050UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_NONE;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    in.any_key_held = true;
    in.now_ms = 1060UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(out.trigger_remote_wakeup);

    memset(s_ps_coulomb_ms, 0, sizeof(s_ps_coulomb_ms));
    s_ps_mock_elapsed_idx = 0U;
    s_ps_mock_elapsed_len = 2U;
    s_ps_mock_elapsed_seq[0] = 10000UL;
    s_ps_mock_elapsed_seq[1] = 20000UL;
    power_save_init(&ctx, &cfg, true, 0UL, &ops);
    power_save_toggle_manual(&ctx, &cfg, &ops);
    memset(&in, 0, sizeof(in));
    in.vbus_present = true;
    in.usb_suspended = true;
    in.now_ms = 100UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_seq[1] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 2U;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(s_ps_coulomb_ms[BATT_TIER_ACTIVE] == 0UL && s_ps_coulomb_ms[BATT_TIER_LIGHT_STOP] == 0UL && s_ps_coulomb_ms[BATT_TIER_DEEP_SLEEP] == 0UL);

    power_save_init(&ctx, &cfg, true, 0UL, &ops);
    power_save_toggle_manual(&ctx, &cfg, &ops);
    memset(&in, 0, sizeof(in));
    in.vbus_present = true;
    in.usb_suspended = false;
    in.any_key_held = true;
    in.matrix_bits[1] = 0x0001U;
    in.now_ms = 10UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    in.now_ms = 700000UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(!ctx.stuck_key_active && ctx.stuck_release_count == 0UL);

    memset(s_ps_coulomb_ms, 0, sizeof(s_ps_coulomb_ms));
    s_ps_mock_elapsed_idx = 0U;
    s_ps_mock_elapsed_len = 5U;
    s_ps_mock_elapsed_seq[0] = 15000UL;
    s_ps_mock_elapsed_seq[1] = 300000UL;
    s_ps_mock_elapsed_seq[2] = 1200000UL;
    s_ps_mock_elapsed_seq[3] = 600000UL;
    s_ps_mock_elapsed_seq[4] = 45000UL;
    power_save_init(&ctx, &cfg, false, 0xFFFFFFF0UL, &ops);
    memset(&in, 0, sizeof(in));
    in.vbus_present = false;
    in.matrix_changed = true;
    in.now_ms = 0x00000020UL;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);

    in.matrix_changed = false;
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 0x00000070UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));

    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_seq[1] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 2U;
    in.now_ms = 0x000000C0UL;
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));

    power_save_enter_soft_lock(&ctx, &ops);
    s_ps_mock_unlock = true;
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 0x000000D0UL;
    assert(!power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.unlock_window_active && !ctx.unlock_hold_active);
    in.unlock_combo_now = true;
    hold_soft_lock_ticks(&ctx, &cfg, &in, &ops, &out, 0x000000D5UL, 0x000000D5UL + POWER_SAVE_UNLOCK_HOLD_MS);
    in.unlock_combo_now = false;

    in.vbus_present = true;
    in.usb_suspended = true;
    in.now_ms = 0x000000D5UL + POWER_SAVE_UNLOCK_HOLD_MS + 0x10UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_NONE;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);

    assert(s_ps_coulomb_ms[BATT_TIER_ACTIVE] == 224UL);
    assert(s_ps_coulomb_ms[BATT_TIER_LIGHT_STOP] == 315000UL);
    assert(s_ps_coulomb_ms[BATT_TIER_DEEP_SLEEP] == 1800000UL);
    assert(s_ps_coulomb_ms[BATT_TIER_USB_SUSPEND] == 0UL);
}

static void test_flash_store_nv_v3(void) {
    mtkb60ble_nv_config_t def;
    mtkb60ble_nv_config_t loaded;
    uint32_t expected_crc;
    uint32_t t0;
    uint16_t i;
    mtkb60ble_nv_config_t old;
    uint8_t *raw;

    assert(flash_store_bsy_timeout_iters(48UL, 2000UL) == 24000000UL);
    assert(flash_store_bsy_timeout_iters(16UL, 2000UL) == 8000000UL);
    assert(flash_store_bsy_timeout_iters(0UL, 5UL) == 20000UL);

    flash_store_test_reset();
    assert(flash_store_test_max_masked_bytes() == 0UL);
    flash_store_fill_defaults(&def);
    assert(def.magic == NV_MAGIC && def.version == NV_VERSION);
    assert(def.light_stop_ms == 50U && def.slow_idle_sec == 60U && def.deep_sleep_sec == 600U && def.ble_wake_ms == 20U);
    assert(def.led_flags == 0x07U && def.debounce_ms == 5U && def.debounce_flags == 0x00U);
    assert((def.qsid_21_magic & 0x80UL) != 0UL);
    expected_crc = hw_crc32_mpeg2_words((const uint32_t *)&def, (NV_SLOT_SIZE / 4U) - 1U, 0xFFFFFFFFUL, 0xFFFFFFFFUL);
    assert(flash_store_compute_crc(&def) == expected_crc);

    raw = flash_store_test_raw();
    memset(raw, 0xAA, NV_SLOT_COUNT * NV_SLOT_SIZE);
    flash_store_load(&loaded, &def);
    assert(flash_store_test_erase_count() == 0UL);
    assert(raw[0] == 0xAAU && loaded.magic == NV_MAGIC && loaded.layout_options == NV_DEFAULT_LAYOUT_OPT);

    flash_store_test_reset();
    old = def;
    old.version = NV_VERSION_EAGER_DEF;
    old.debounce_flags = 0x01U;
    old.light_stop_ms = 123U;
    old.keymap[1][2][3] = 0x1234U;
    old.crc32 = flash_store_compute_crc(&old);
    memcpy(flash_store_test_raw(), &old, sizeof(old));
    flash_store_load(&loaded, 0);
    assert(loaded.version == NV_VERSION && loaded.debounce_flags == 0x00U);
    assert(loaded.light_stop_ms == 123U && loaded.keymap[1][2][3] == 0x1234U);
    assert(flash_store_test_erase_count() == 0UL && flash_store_slot_count() == 1U);
    old.debounce_flags = 0x00U;
    old.version = NV_VERSION;
    old.crc32 = loaded.crc32;
    assert(memcmp(&old, &loaded, sizeof(old)) == 0);
    loaded.debounce_flags = 0x01U;
    assert(flash_store_save(&loaded));
    flash_store_load(&loaded, 0);
    assert(loaded.version == NV_VERSION && loaded.debounce_flags == 0x01U);
    {
        static const uint16_t pairs[][2] = {
            {0x08U, 0x08U}, {0x00U, 0x00U}, {0x10U, 0x80U}, {0x18U, 0xC0U}, {0x02U, 0x08U}, {0x06U, 0x18U}, {0x1FU, 0xDCU}, {0xFFFFU, 0xDCU},
        };
        for (i = 0U; i < sizeof(pairs) / sizeof(pairs[0]); ++i) {
            old.version = NV_VERSION_FLAT_LAYOUT;
            old.layout_options = pairs[i][0];
            old.crc32 = flash_store_compute_crc(&old);
            flash_store_test_reset();
            memcpy(flash_store_test_raw(), &old, sizeof(old));
            flash_store_load(&loaded, 0);
            assert(loaded.version == NV_VERSION && loaded.layout_options == pairs[i][1]);
        }
    }
    old.version = NV_VERSION + 1U;
    old.crc32 = flash_store_compute_crc(&old);
    flash_store_test_reset();
    memcpy(flash_store_test_raw(), &old, sizeof(old));
    flash_store_load(&loaded, 0);
    assert(loaded.light_stop_ms == 50U && loaded.version == NV_VERSION);
    old.version = 2U;
    old.crc32 = flash_store_compute_crc(&old);
    flash_store_test_reset();
    memcpy(flash_store_test_raw(), &old, sizeof(old));
    flash_store_load(&loaded, 0);
    assert(loaded.light_stop_ms == 50U);

    flash_store_test_reset();
    for (i = 0U; i < 10U; ++i) {
        def.light_stop_ms = (uint16_t)(50U + i);
        assert(flash_store_save(&def));
        assert(flash_store_test_max_masked_bytes() == 1UL);
        assert(flash_store_slot_count() == (i + 1U));
    }
    assert(flash_store_compact_if_nearly_full(&def));
    assert(flash_store_test_erase_count() == 0UL && flash_store_slot_count() == 10U);
    for (i = 10U; i < NV_SLOT_COUNT; ++i) {
        def.light_stop_ms = (uint16_t)(50U + i);
        assert(flash_store_save(&def));
    }
    assert(flash_store_slot_count() == 12U && flash_store_test_erase_count() == 0UL);

    raw = flash_store_test_raw();
    raw[11U * NV_SLOT_SIZE + 8U] ^= 0xFFU;
    flash_store_load(&loaded, &def);
    assert(loaded.light_stop_ms == 60U);

    assert(flash_store_compact_if_nearly_full(&def));
    assert(flash_store_test_erase_count() == 1UL);
    assert(flash_store_slot_count() == 1U);

    for (i = 1U; i < NV_SLOT_COUNT; ++i) {
        def.light_stop_ms = (uint16_t)(100U + i);
        assert(flash_store_save(&def));
    }
    assert(flash_store_slot_count() == 12U);
    flash_store_test_set_erase_fail(true);
    def.light_stop_ms = 221U;
    assert(!flash_store_save(&def));
    flash_store_load(&loaded, &def);
    assert(loaded.light_stop_ms == 111U && flash_store_slot_count() == 12U);
    flash_store_test_set_erase_fail(false);

    def.light_stop_ms = 222U;
    assert(flash_store_save(&def));
    assert(flash_store_test_erase_count() == 2UL);
    assert(flash_store_slot_count() == 1U);
    flash_store_load(&loaded, 0);
    assert(loaded.light_stop_ms == 222U);

    flash_store_test_reset();
    def.light_stop_ms = 50U;
    assert(flash_store_save(&def));
    def.light_stop_ms = 51U;
    assert(flash_store_save(&def));
    flash_store_test_fail_after_bytes(600UL);
    def.light_stop_ms = 52U;
    assert(!flash_store_save(&def));
    flash_store_load(&loaded, &def);
    assert(loaded.light_stop_ms == 51U);
    flash_store_test_fail_after_bytes(0xFFFFFFFFUL);
    def.light_stop_ms = 53U;
    assert(flash_store_save(&def));
    assert(flash_store_slot_count() == 4U);
    flash_store_load(&loaded, &def);
    assert(loaded.light_stop_ms == 53U);

    raw = flash_store_test_raw();
    raw[3U * NV_SLOT_SIZE + NV_SLOT_SIZE - 4U] ^= 0x01U;
    flash_store_load(&loaded, &def);
    assert(loaded.light_stop_ms == 51U);

    assert(flash_store_calc_missed_ms(400UL, 350UL) == 50UL);
    assert(flash_store_calc_missed_ms(400UL, 450UL) == 0UL);
    clock_test_set_millis(1000UL);
    flash_store_test_set_sim_stall_ms(400UL, 30UL);
    t0 = millis();
    assert(flash_store_save(&def));
    assert((millis() - t0) == 30UL);
    t0 = millis();
    assert(flash_store_erase_all());
    assert((millis() - t0) == 400UL);
    flash_store_test_set_sim_systick_ms(350UL);
    t0 = millis();
    assert(flash_store_erase_all());
    assert((millis() - t0) == 400UL);
    flash_store_test_set_sim_systick_ms(0UL);
    flash_store_test_set_sim_stall_ms(0UL, 0UL);

    flash_store_test_set_bsy_timeout(true);
    assert(!flash_store_save(&def));
    assert(!flash_store_test_is_locked());
    assert(!flash_store_erase_all());
    assert(!flash_store_test_is_locked());
    flash_store_test_set_bsy_timeout(false);

    flash_store_test_set_fail(true);
    assert(!flash_store_save(&def));
    assert(flash_store_test_is_locked());
    flash_store_test_set_fail(false);
    assert(flash_store_erase_all());
    assert(flash_store_slot_count() == 0U);

    {
        uint32_t s0;
        uint8_t rep;

        flash_store_load(&loaded, &def);
        s0 = flash_store_test_scan_count();
        for (rep = 0U; rep < 50U; ++rep) {
            assert(flash_store_slot_count() == 0U);
        }
        assert(flash_store_test_scan_count() == s0);
        for (rep = 0U; rep < (NV_SLOT_COUNT - 1U); ++rep) {
            def.light_stop_ms = (uint16_t)(200U + rep);
            assert(flash_store_save(&def));
            assert(flash_store_slot_count() == (uint16_t)(rep + 1U));
        }
        assert(flash_store_compact_if_nearly_full(&def));
        assert(flash_store_slot_count() == 1U && flash_store_test_scan_count() == s0);
        assert(flash_store_erase_all());
        assert(flash_store_slot_count() == 0U && flash_store_test_scan_count() == s0);
    }
}

static void test_keymap_dynamic_engines(void) {
    mtkb60ble_nv_config_t cfg;
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS] = { 0 };
    uint16_t mpos = 0U;

    init_test_cfg(&cfg);
    cfg.keymap[0][0][0] = QK_MACRO_MIN;
    cfg.keymap[0][0][1] = QK_TAP_DANCE_MIN;
    cfg.keymap[0][0][2] = 0x002AU;
    cfg.keymap[0][0][3] = KC_A;
    cfg.keymap[0][0][4] = QK_ALT_REPEAT;
    cfg.keymap[0][0][5] = (uint16_t)(QK_TAP_DANCE_MIN + 1U);
    cfg.keymap[0][0][6] = (uint16_t)(QK_TAP_DANCE_MIN + 2U);
    cfg.keymap[0][0][7] = (uint16_t)(QK_MACRO_MIN + 1U);
    cfg.keymap[0][0][8] = 0x0007U;
    cfg.keymap[0][0][9] = QK_MO(1U);
    cfg.keymap[0][0][10] = QK_TG(1U);
    cfg.keymap[1][0][8] = 0x000CU;
    cfg.keymap[1][0][11] = 0x000AU;
    cfg.keymap[1][0][12] = 0x0009U;
    cfg.keymap[0][2][1] = 0x0016U;
    cfg.keymap[0][2][2] = 0x0005U;
    cfg.keymap[0][4][0] = KC_LSHIFT;

    cfg.macro_buf[mpos++] = 'A';
    cfg.macro_buf[mpos++] = 0x01U;
    cfg.macro_buf[mpos++] = 0x04U;
    cfg.macro_buf[mpos++] = 31U;
    cfg.macro_buf[mpos++] = 1U;
    cfg.macro_buf[mpos++] = 0x01U;
    cfg.macro_buf[mpos++] = 0x05U;
    cfg.macro_buf[mpos++] = 0x05U;
    cfg.macro_buf[mpos++] = 0x01U;
    cfg.macro_buf[mpos++] = 0U;

    cfg.macro_buf[mpos++] = 0x08U;
    cfg.macro_buf[mpos++] = 0x1BU;
    cfg.macro_buf[mpos++] = 0x7FU;
    cfg.macro_buf[mpos++] = 0x01U;
    cfg.macro_buf[mpos++] = 0x05U;
    cfg.macro_buf[mpos++] = 0x52U;
    cfg.macro_buf[mpos++] = 0xFFU;
    cfg.macro_buf[mpos++] = 0x01U;
    cfg.macro_buf[mpos++] = 0x05U;
    cfg.macro_buf[mpos++] = 0x01U;
    cfg.macro_buf[mpos++] = 0xFFU;
    cfg.macro_buf[mpos++] = 0x01U;
    cfg.macro_buf[mpos++] = 0x05U;
    cfg.macro_buf[mpos++] = (uint8_t)(QK_MO(1U) & 0xFFU);
    cfg.macro_buf[mpos++] = (uint8_t)(QK_MO(1U) >> 8U);
    cfg.macro_buf[mpos++] = 0x01U;
    cfg.macro_buf[mpos++] = 0x05U;
    cfg.macro_buf[mpos++] = (uint8_t)(KC_USER_MAC_MCTL & 0xFFU);
    cfg.macro_buf[mpos++] = (uint8_t)(KC_USER_MAC_MCTL >> 8U);
    cfg.macro_buf[mpos++] = 0U;

    cfg.tap_dances[0].on_tap = KC_A;
    cfg.tap_dances[0].on_hold = KC_LCTRL;
    cfg.tap_dances[0].on_double_tap = 0x0005U;
    cfg.tap_dances[0].on_tap_hold = 0x0006U;
    cfg.tap_dances[0].tapping_term = 120U;

    cfg.tap_dances[1].on_tap = KC_A;
    cfg.tap_dances[1].on_hold = QK_MO(1U);
    cfg.tap_dances[1].on_double_tap = KC_NO;
    cfg.tap_dances[1].on_tap_hold = KC_NO;
    cfg.tap_dances[1].tapping_term = 120U;

    cfg.tap_dances[2].on_tap = 0x00A9U;
    cfg.tap_dances[2].on_hold = QK_BOOT;
    cfg.tap_dances[2].on_double_tap = KC_NO;
    cfg.tap_dances[2].on_tap_hold = KC_NO;
    cfg.tap_dances[2].tapping_term = 120U;

    cfg.combos[0].keys[0] = KC_A;
    cfg.combos[0].keys[1] = 0x0016U;
    cfg.combos[0].output = KC_ESC;

    cfg.combos[1].keys[0] = KC_A;
    cfg.combos[1].keys[1] = 0x0016U;
    cfg.combos[1].keys[2] = 0x0007U;
    cfg.combos[1].output = QK_BOOT;

    cfg.combos[2].keys[0] = 0x0009U;
    cfg.combos[2].keys[1] = 0x000AU;
    cfg.combos[2].output = 0x00A9U;

    cfg.key_overrides[0].trigger = 0x002AU;
    cfg.key_overrides[0].replacement = 0x004CU;
    cfg.key_overrides[0].layers = 0x0001U;
    cfg.key_overrides[0].trigger_mods = 0x22U;
    cfg.key_overrides[0].negative_mod_mask = 0x11U;
    cfg.key_overrides[0].suppressed_mods = 0x22U;
    cfg.key_overrides[0].options = 0x80U;

    cfg.key_overrides[1].trigger = 0x0016U;
    cfg.key_overrides[1].replacement = 0x0104U;
    cfg.key_overrides[1].layers = 0x0001U;
    cfg.key_overrides[1].trigger_mods = 0x22U;
    cfg.key_overrides[1].options = 0x80U;

    cfg.alt_repeats[0].keycode = KC_A;
    cfg.alt_repeats[0].alt_keycode = 0x0005U;
    cfg.alt_repeats[0].allowed_mods = 0x00U;
    cfg.alt_repeats[0].options = 0x0AU;

    cfg.alt_repeats[1].keycode = 0x0000U;
    cfg.alt_repeats[1].alt_keycode = 0x0007U;
    cfg.alt_repeats[1].allowed_mods = 0xFFU;
    cfg.alt_repeats[1].options = 0x09U;

    keymap_state_init(&st);

    mat[0] = (1U << 0U);
    keymap_process_matrix(&cfg, mat, 10UL, &st, &out);
    assert(out.mods == 0x02U && out.keys[0] == KC_A && out.progress_tick);
    assert(keymap_has_pending_work(&st));
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 30UL, &st, &out);
    assert(out.keys[0] == 0U && out.progress_tick);
    keymap_process_matrix(&cfg, mat, 70UL, &st, &out);
    assert(out.mods == 0x01U && out.keys[0] == 0x05U);
    keymap_process_matrix(&cfg, mat, 90UL, &st, &out);
    assert(!keymap_has_pending_work(&st) && out.keys[0] == 0U);

#if ENABLE_VIAL
    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 100UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 120UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 230UL, &st, &out);
    assert(out.keys[0] == KC_A && st.last_sent_kc == KC_A);
    keymap_process_matrix(&cfg, mat, 250UL, &st, &out);

    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 300UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 430UL, &st, &out);
    assert(out.mods == 0x01U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 440UL, &st, &out);

    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 500UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 520UL, &st, &out);
    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 540UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 560UL, &st, &out);
    assert(out.keys[0] == 0x05U);
    keymap_process_matrix(&cfg, mat, 580UL, &st, &out);

    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 600UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 620UL, &st, &out);
    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 640UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 770UL, &st, &out);
    assert(out.keys[0] == 0x06U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 780UL, &st, &out);

    mat[0] = (1U << 5U);
    keymap_process_matrix(&cfg, mat, 800UL, &st, &out);
    mat[0] = (1U << 5U);
    mat[2] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 815UL, &st, &out);
    assert(out.keys[0] == KC_A);
    keymap_process_matrix(&cfg, mat, 825UL, &st, &out);
    assert(out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 835UL, &st, &out);
    assert(out.keys[0] == 0x05U);
    mat[0] = 0U;
    mat[2] = 0U;
    keymap_process_matrix(&cfg, mat, 855UL, &st, &out);

    cfg.tap_dances[1].on_tap_hold = 0x0008U;
    mat[0] = (1U << 5U);
    keymap_process_matrix(&cfg, mat, 900UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 915UL, &st, &out);
    mat[0] = (1U << 5U);
    keymap_process_matrix(&cfg, mat, 930UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 945UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 950UL, &st, &out);
    assert(out.keys[0] == KC_A);
    keymap_process_matrix(&cfg, mat, 955UL, &st, &out);
    assert(out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 965UL, &st, &out);
    assert(out.keys[0] == KC_A);
    keymap_process_matrix(&cfg, mat, 975UL, &st, &out);
    assert(out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 985UL, &st, &out);

    cfg.tap_dances[1].on_double_tap = 0x0005U;
    cfg.tap_dances[1].on_tap_hold = KC_NO;
    mat[0] = (1U << 5U);
    keymap_process_matrix(&cfg, mat, 1000UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1015UL, &st, &out);
    mat[0] = (1U << 5U);
    keymap_process_matrix(&cfg, mat, 1030UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 1170UL, &st, &out);
    assert(out.keys[0] == KC_A);
    keymap_process_matrix(&cfg, mat, 1185UL, &st, &out);
    assert(out.keys[0] == 0U);
    mat[0] = (uint16_t)((1U << 5U) | (1U << 8U));
    keymap_process_matrix(&cfg, mat, 1190UL, &st, &out);
    assert(out.keys[0] == 0x0CU);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1210UL, &st, &out);

    mat[0] = (1U << 6U);
    keymap_process_matrix(&cfg, mat, 1250UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1265UL, &st, &out);
    assert(out.consumer_usage == 0x00E9U);
    keymap_process_matrix(&cfg, mat, 1285UL, &st, &out);

    mat[0] = (1U << 6U);
    keymap_process_matrix(&cfg, mat, 1300UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 1440UL, &st, &out);
    assert(out.action_event == QK_BOOT);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1460UL, &st, &out);

    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 1500UL, &st, &out);
    assert(out.keys[0] == 0U);
    mat[2] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 1520UL, &st, &out);
    assert(out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 1590UL, &st, &out);
    assert(out.keys[0] == KC_ESC && st.last_sent_kc == KC_ESC);
    mat[0] = 0U;
    mat[2] = 0U;
    keymap_process_matrix(&cfg, mat, 1600UL, &st, &out);

    mat[0] = (uint16_t)((1U << 3U) | (1U << 8U));
    mat[2] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 1650UL, &st, &out);
    assert(out.action_event == QK_BOOT);
    mat[0] = 0U;
    mat[2] = 0U;
    keymap_process_matrix(&cfg, mat, 1660UL, &st, &out);

    mat[0] = (1U << 9U);
    keymap_process_matrix(&cfg, mat, 1700UL, &st, &out);
    mat[0] = (uint16_t)((1U << 9U) | (1U << 11U) | (1U << 12U));
    keymap_process_matrix(&cfg, mat, 1710UL, &st, &out);
    assert(out.consumer_usage == 0x00E9U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1730UL, &st, &out);

    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 1800UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 1860UL, &st, &out);
    assert(out.keys[0] == KC_A && st.last_sent_kc == KC_A);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1870UL, &st, &out);

    mat[0] = (1U << 4U);
    keymap_process_matrix(&cfg, mat, 1900UL, &st, &out);
    assert(out.keys[0] == 0x05U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1910UL, &st, &out);
    mat[0] = (1U << 4U);
    keymap_process_matrix(&cfg, mat, 1920UL, &st, &out);
    assert(out.keys[0] == KC_A);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1930UL, &st, &out);

    mat[4] = (1U << 0U);
    keymap_process_matrix(&cfg, mat, 1940UL, &st, &out);
    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 1950UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 2020UL, &st, &out);
    assert(out.keys[0] == KC_A && out.mods == 0x02U && st.last_sent_mods == 0x02U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 2030UL, &st, &out);
    mat[0] = (1U << 4U);
    keymap_process_matrix(&cfg, mat, 2040UL, &st, &out);
    assert(out.keys[0] == 0x07U);
    mat[0] = 0U;
    mat[4] = 0U;
    keymap_process_matrix(&cfg, mat, 2050UL, &st, &out);
#else
    cfg.keymap[0][0][13] = QK_REPEAT;
    mat[0] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 100UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 300UL, &st, &out);
    assert(out.keys[0] == 0U && out.mods == 0U && out.action_event == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 320UL, &st, &out);
    assert(out.keys[0] == 0U && out.mods == 0U);

    mat[0] = (1U << 3U);
    mat[2] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 1500UL, &st, &out);
    assert(out.keys[0] == KC_A && out.keys[1] == 0x0016U);
    mat[0] = 0U;
    mat[2] = 0U;
    keymap_process_matrix(&cfg, mat, 1520UL, &st, &out);

    mat[0] = (1U << 3U);
    keymap_process_matrix(&cfg, mat, 1800UL, &st, &out);
    assert(out.keys[0] == KC_A && st.last_sent_kc == KC_A);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1820UL, &st, &out);

    mat[0] = (1U << 13U);
    keymap_process_matrix(&cfg, mat, 1840UL, &st, &out);
    assert(out.keys[0] == KC_A);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1860UL, &st, &out);

    mat[0] = (1U << 4U);
    keymap_process_matrix(&cfg, mat, 1900UL, &st, &out);
    assert(out.keys[0] == 0U && out.mods == 0U);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1920UL, &st, &out);
#endif

    mat[0] = (1U << 7U);
    keymap_process_matrix(&cfg, mat, 2100UL, &st, &out);
    assert(out.keys[0] == KC_BSPC);
    keymap_process_matrix(&cfg, mat, 2120UL, &st, &out);
    assert(out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 2130UL, &st, &out);
    assert(out.keys[0] == KC_ESC);
    keymap_process_matrix(&cfg, mat, 2150UL, &st, &out);
    assert(out.keys[0] == 0U);
    keymap_process_matrix(&cfg, mat, 2160UL, &st, &out);
    assert(out.keys[0] == 0x004CU);
    keymap_process_matrix(&cfg, mat, 2180UL, &st, &out);
    assert(out.keys[0] == 0U && out.consumer_usage == 0U);
    keymap_process_matrix(&cfg, mat, 2190UL, &st, &out);
    assert(out.keys[0] == 0U && out.consumer_usage == 0x029FU);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 2220UL, &st, &out);

#if ENABLE_VIAL
    mat[4] = (1U << 0U);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2300UL, &st, &out);
    assert(out.keys[0] == 0x004CU && out.mods == 0U);
    cfg.key_overrides[0].options = 0x00U;
    keymap_process_matrix(&cfg, mat, 2310UL, &st, &out);
    assert(out.keys[0] == 0x002AU && out.mods == 0x02U);
    mat[0] = 0U;
    mat[4] = 0U;
    keymap_process_matrix(&cfg, mat, 2320UL, &st, &out);

    mat[4] = (1U << 0U);
    keymap_process_matrix(&cfg, mat, 2330UL, &st, &out);
    mat[2] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 2340UL, &st, &out);
    keymap_process_matrix(&cfg, mat, 2400UL, &st, &out);
    assert(out.keys[0] == 0x04U && (out.mods & 0x01U) != 0U);
    mat[2] = 0U;
    mat[4] = 0U;
    keymap_process_matrix(&cfg, mat, 2420UL, &st, &out);

    cfg.key_overrides[0].options = 0x80U;
    mat[0] = (1U << 10U);
    keymap_process_matrix(&cfg, mat, 2440UL, &st, &out);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 2450UL, &st, &out);
    mat[4] = (1U << 0U);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2460UL, &st, &out);
    assert(out.keys[0] == 0x002AU);
    memset(mat, 0, sizeof(mat));
    keymap_process_matrix(&cfg, mat, 2480UL, &st, &out);

    cfg.keymap[0][3][4] = 0x0006U;
    cfg.key_overrides[1].trigger = 0x0006U;
    cfg.key_overrides[1].replacement = 0x5221U;
    cfg.key_overrides[1].layers = 0xFFFFU;
    cfg.key_overrides[1].options = 0x80U;
    mat[3] = (1U << 4U);
    keymap_process_matrix(&cfg, mat, 2490UL, &st, &out);
    assert(out.keys[0] == 0x0006U && out.mods == 0U && out.action_event == 0U);
    memset(mat, 0, sizeof(mat));
    keymap_process_matrix(&cfg, mat, 2500UL, &st, &out);
#else
    mat[4] = (1U << 0U);
    mat[0] = (1U << 2U);
    keymap_process_matrix(&cfg, mat, 2300UL, &st, &out);
    assert(out.keys[0] == 0x002AU && out.mods == 0x02U);
    memset(mat, 0, sizeof(mat));
    keymap_process_matrix(&cfg, mat, 2320UL, &st, &out);
#endif
}

static void test_vial_hid_unlock_helper(
    mtkb60ble_nv_config_t *nv,
    power_save_ctx_t *pwr,
    vial_telemetry_view_t *view,
    vial_actions_t *act,
    uint32_t poll_step_ms
) {
    uint8_t rx[32];
    uint8_t tx[32];
    uint8_t prev_cnt;
    uint32_t elapsed = 0UL;

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x06U;
    vial_hid_process_packet(rx, tx, nv, pwr, view, act);
    assert(tx[1] == 1U && tx[2] == VIAL_UNLOCK_COUNTER_MAX);

    view->matrix_bits[UNLOCK_ROW_0] = (uint16_t)(1U << UNLOCK_COL_0);
    view->matrix_bits[UNLOCK_ROW_1] = (uint16_t)(1U << UNLOCK_COL_1);
    rx[1] = 0x07U;
    vial_hid_process_packet(rx, tx, nv, pwr, view, act);
    assert(tx[0] == 0U && tx[2] == VIAL_UNLOCK_COUNTER_MAX);
    prev_cnt = tx[2];

    while (!vial_hid_is_unlocked_at(view->uptime_ms) && elapsed < (VIAL_UNLOCK_HOLD_MS + 1000UL)) {
        view->uptime_ms += poll_step_ms;
        elapsed += poll_step_ms;
        vial_hid_process_packet(rx, tx, nv, pwr, view, act);
        assert(tx[2] <= prev_cnt);
        prev_cnt = tx[2];
    }
    assert(vial_hid_is_unlocked_at(view->uptime_ms) && tx[0] == 1U && tx[2] == 0U);
    view->matrix_bits[UNLOCK_ROW_0] = 0U;
    view->matrix_bits[UNLOCK_ROW_1] = 0U;
}

static void test_vial_hid_protocol_and_security(void) {
    mtkb60ble_nv_config_t nv;
    power_save_ctx_t pwr;
    vial_telemetry_view_t view;
    vial_actions_t act;
    uint8_t rx[32];
    uint8_t tx[32];
#if ENABLE_VIAL
    uint32_t last_blk;
#endif
    uint16_t saved_k0;
    uint16_t saved_kc;

    flash_store_fill_defaults(&nv);
    memset(&pwr, 0, sizeof(pwr));
    memset(&view, 0, sizeof(view));
    pwr.state = PWR_STATE_BLE_ACTIVE;
    pwr.override = TRANSPORT_FORCE_BLE;
    pwr.wk_pin_high = true;
    view.sysclk_mhz = 16UL;
    view.batt_pct = 85U;
    view.batt_vdda_mv = 3260U;
    view.batt_vref_raw = 1545U;
    view.nv_slots_used = 3U;

    vial_hid_init();
    assert(!vial_hid_is_unlocked_at(0UL));

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x01U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[1] == 0x00U && tx[2] == (ENABLE_VIA ? 0x0DU : 0x09U));

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x02U;
    rx[1] = 0x02U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[4] == 0U && tx[5] == NV_DEFAULT_LAYOUT_OPT);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x03U;
    rx[1] = 0x02U;
    rx[5] = 0x01U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(nv.layout_options == 1U && act.req_save_nv);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x0CU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[1] == NV_MACRO_COUNT);
    rx[0] = 0x0DU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(((uint16_t)tx[1] << 8U) == NV_MACRO_BUF_SIZE || (uint16_t)(((uint16_t)tx[1] << 8U) | tx[2]) == NV_MACRO_BUF_SIZE);
    rx[0] = 0x11U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[1] == KEYMAP_LAYERS);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x00U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
#if ENABLE_VIAL
    assert(read_le32(&tx[0]) == VIAL_PROTOCOL_VER);

    rx[1] = 0x01U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(read_le32(&tx[0]) == VIAL_DEF_XZ_LEN);

    rx[1] = 0x02U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[1] == 0x37U && tx[2] == 0x7AU && tx[3] == 0x58U && tx[4] == 0x5AU && tx[5] == 0x00U);
    last_blk = ((uint32_t)VIAL_DEF_XZ_LEN - 1UL) / 32UL;
    write_le32(&rx[2], last_blk);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == vial_def_xz[last_blk * 32UL]);
    write_le32(&rx[2], last_blk + 1UL);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0U && tx[31] == 0U);
#else
    assert(read_le32(&tx[0]) == 0xFFFFFFFFUL);
    rx[1] = 0x01U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);
#endif

    rx[1] = 0x05U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0U && tx[2] == UNLOCK_ROW_0 && tx[3] == UNLOCK_COL_0 && tx[4] == UNLOCK_ROW_1 && tx[5] == UNLOCK_COL_1);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x0AU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && !act.req_factory_reset);

    rx[0] = 0x0BU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && !act.req_bootloader);

    rx[0] = 0x0FU;
    rx[3] = 2U;
    rx[4] = 'X';
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && nv.macro_buf[0] != 'X');

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x10U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x05U;
    rx[4] = (uint8_t)(QK_BOOT >> 8U);
    rx[5] = (uint8_t)(QK_BOOT & 0xFFU);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && nv.keymap[0][0][0] != QK_BOOT);

    rx[4] = (uint8_t)(QK_CLEAR_EEPROM >> 8U);
    rx[5] = (uint8_t)(QK_CLEAR_EEPROM & 0xFFU);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && nv.keymap[0][0][0] != QK_CLEAR_EEPROM);

    saved_k0 = nv.keymap[0][0][0];
    saved_kc = nv.keymap[0][0][1];
    memset(rx, 0, sizeof(rx));
    rx[0] = 0x13U;
    rx[1] = 0x00U;
    rx[2] = 0x00U;
    rx[3] = 4U;
    rx[4] = 0x00U;
    rx[5] = KC_A;
    rx[6] = (uint8_t)(QK_BOOT >> 8U);
    rx[7] = (uint8_t)(QK_BOOT & 0xFFU);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && nv.keymap[0][0][0] == saved_k0 && nv.keymap[0][0][1] == saved_kc);

    rx[2] = 0x01U;
    rx[3] = 3U;
    rx[4] = 0xAAU;
    rx[5] = (uint8_t)(QK_BOOT >> 8U);
    rx[6] = (uint8_t)(QK_BOOT & 0xFFU);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && nv.keymap[0][0][0] == saved_k0 && nv.keymap[0][0][1] == saved_kc);

    rx[2] = 0x02U;
    rx[3] = 1U;
    rx[4] = (uint8_t)(QK_BOOT >> 8U);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0x13U);
    rx[2] = 0x03U;
    rx[3] = 1U;
    rx[4] = (uint8_t)(QK_BOOT & 0xFFU);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && nv.keymap[0][0][1] != QK_BOOT);
    nv.keymap[0][0][1] = saved_kc;

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x0DU;
    rx[2] = 0x04U;
    rx[12] = (uint8_t)(QK_BOOT & 0xFFU);
    rx[13] = (uint8_t)(QK_BOOT >> 8U);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x02U;
    rx[1] = 0x03U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x02U;
    rx[2] = 0x01U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && pwr.override == TRANSPORT_FORCE_BLE);

    rx[2] = 0xFFU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[2] == 0x00U && tx[3] == TRANSPORT_FORCE_BLE);

    rx[1] = 0x11U;
    rx[2] = ENABLE_VIA ? NV_HOST_VIAL : NV_HOST_VIA;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && nv.host_mode == (ENABLE_VIA ? NV_HOST_VIA : NV_HOST_VIAL));

    rx[2] = 0xFFU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[2] == 0x00U && tx[3] == (ENABLE_VIA ? NV_HOST_VIA : NV_HOST_VIAL));

    rx[1] = 0x04U;
    rx[2] = 0x04U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && !act.req_ble_cmd);

    rx[1] = 0x07U;
    rx[2] = 1U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && act.req_soft_lock == 0U);

    rx[1] = 0x03U;
    rx[2] = 60U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && nv.light_stop_ms == 50U);

    rx[1] = 0xB0U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && !act.req_bootloader);

    rx[1] = 0xB1U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && !act.req_reboot);

    rx[1] = 0x01U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[2] == 0x00U && tx[3] == PWR_STATE_BLE_ACTIVE && tx[9] == 3U);

    rx[1] = 0x08U;
    rx[2] = 1U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[3] == 85U && act.req_batt_sample);

    rx[1] = 0x10U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[3] == FW_VERSION_MAJOR && tx[4] == FW_VERSION_MINOR);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x99U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x12U;
    rx[1] = (uint8_t)(722U >> 8U);
    rx[2] = (uint8_t)(722U & 0xFFU);
    rx[3] = 28U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0x12U);
    rx[2] = (uint8_t)(723U & 0xFFU);
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);
    rx[3] = 29U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x04U;
    rx[1] = KEYMAP_LAYERS;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);
    rx[0] = 0x0EU;
    rx[1] = (uint8_t)(NV_MACRO_BUF_SIZE >> 8U);
    rx[2] = (uint8_t)(NV_MACRO_BUF_SIZE & 0xFFU);
    rx[3] = 1U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x06U;
    view.uptime_ms = 1000UL;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    view.matrix_bits[UNLOCK_ROW_0] = (uint16_t)(1U << UNLOCK_COL_0);
    view.matrix_bits[UNLOCK_ROW_1] = (uint16_t)(1U << UNLOCK_COL_1);
    rx[1] = 0x07U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    view.uptime_ms = 2000UL;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[2] == 10U);
    view.matrix_bits[UNLOCK_ROW_0] = 0U;
    view.uptime_ms = 2200UL;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[2] == VIAL_UNLOCK_COUNTER_MAX && !vial_hid_is_unlocked_at(view.uptime_ms));
    view.uptime_ms += VIAL_UNLOCK_ATTEMPT_TIMEOUT_MS;
    vial_hid_tick(view.uptime_ms);
    rx[1] = 0x05U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[1] == 0U);

    view.uptime_ms += 100UL;
    test_vial_hid_unlock_helper(&nv, &pwr, &view, &act, 200UL);
    tud_suspend_cb(false);
    assert(!vial_hid_is_unlocked_at(view.uptime_ms));
    test_vial_hid_unlock_helper(&nv, &pwr, &view, &act, 50UL);
    tud_mount_cb();
    assert(!vial_hid_is_unlocked_at(view.uptime_ms));
    test_vial_hid_unlock_helper(&nv, &pwr, &view, &act, 50UL);
    tud_umount_cb();
    assert(!vial_hid_is_unlocked_at(view.uptime_ms));
    test_vial_hid_unlock_helper(&nv, &pwr, &view, &act, 50UL);
    usb_stack_stop();
    assert(!vial_hid_is_unlocked_at(view.uptime_ms));

    test_vial_hid_unlock_helper(&nv, &pwr, &view, &act, 200UL);
    assert(vial_hid_is_unlocked_at(view.uptime_ms + VIAL_UNLOCK_TIMEOUT_MS - 1UL));
    assert(!vial_hid_is_unlocked_at(view.uptime_ms + VIAL_UNLOCK_TIMEOUT_MS));

    test_vial_hid_unlock_helper(&nv, &pwr, &view, &act, 200UL);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0xB1U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[1] == 0xB1U && tx[2] == 0x00U && act.req_reboot && !act.req_bootloader);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x02U;
    rx[1] = 0x03U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0x02U && tx[2] == 0U && tx[3] == 0U);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x04U;
    rx[2] = 0x0EU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && !act.req_ble_cmd);

    rx[2] = 0x04U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[2] == 0x00U && act.req_ble_cmd && act.ble_cmd == 0x04U);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x05U;
    rx[2] = 0x02U;
    rx[3] = 0x04U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
#ifdef DEBUG_SYNTH_KEY
    assert(tx[0] == 0xFDU && tx[2] == 0x00U && act.req_synth_key && act.synth_kc == 0x04U);
#else
    assert(tx[0] == 0xFFU);
#endif

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x03U;
    rx[2] = 100U;
    rx[4] = 0x2CU;
    rx[5] = 0x01U;
    rx[6] = 30U;
    rx[8] = 0x05U;
    rx[9] = 7U;
    rx[10] = 0U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFDU && tx[2] == 0x00U && nv.light_stop_ms == 100U && nv.debounce_ms == 7U && act.req_save_nv);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x0AU;
    rx[2] = 0x05U;
    rx[3] = 50U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && !act.req_led_test);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x09U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
#if ENABLE_VIAL
    assert(tx[0] == 1U && tx[2] == 2U && tx[4] == 7U && tx[6] == 8U && tx[8] == 21U && tx[10] == 22U && tx[12] == 0xFFU);
    rx[2] = 2U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 7U && tx[8] == 0xFFU);
    rx[2] = 22U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && tx[1] == 0xFFU);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x0AU;
    rx[2] = 99U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x0BU;
    rx[2] = 22U;
    rx[4] = 1U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(nv.qsid_22_permissive_hold == 1U && (nv.qsid_08_taphold_flags & 0x01U) == 0x01U);

    rx[2] = 8U;
    rx[4] = 0x51U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(nv.qsid_08_taphold_flags == 0x51U && nv.qsid_22_permissive_hold == 1U);

    rx[2] = 8U;
    rx[4] = 0x08U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(nv.qsid_08_taphold_flags == 0x08U && nv.qsid_22_permissive_hold == 0U);

    rx[1] = 0x0CU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(nv.qsid_08_taphold_flags == 0U && nv.qsid_07_tapping_term_ms == NV_DEFAULT_TAP_TERM);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFEU;
    rx[1] = 0x0DU;
    rx[2] = 0x00U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == NV_TAP_DANCE_COUNT && tx[1] == NV_COMBO_COUNT && tx[2] == NV_KEY_OVERRIDE_COUNT && tx[3] == NV_ALT_REPEAT_COUNT);

    rx[2] = 0x01U;
    rx[3] = NV_TAP_DANCE_COUNT;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);

    rx[2] = 0x04U;
    rx[3] = 0U;
    rx[4] = 0x04U;
    rx[6] = 0x16U;
    rx[12] = 0x29U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(nv.combos[0].keys[0] == 0x0004U && nv.combos[0].output == 0x0029U);
    rx[2] = 0x03U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[1] == 0x04U && tx[9] == 0x29U);

    rx[2] = 0x06U;
    rx[3] = 1U;
    rx[4] = 0x2AU;
    rx[6] = 0x4CU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(nv.key_overrides[1].trigger == 0x002AU && nv.key_overrides[1].replacement == 0x004CU);
    rx[2] = 0x05U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[1] == 0x2AU && tx[3] == 0x4CU);

    rx[2] = 0x06U;
    rx[3] = 2U;
    rx[4] = 0x06U;
    rx[5] = 0x00U;
    rx[6] = 0x21U;
    rx[7] = 0x52U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU && nv.key_overrides[2].trigger == 0U);
    rx[6] = 0x00U;
    rx[7] = 0x7EU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);
    rx[6] = 0x05U;
    rx[7] = 0x02U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0x00U && nv.key_overrides[2].replacement == 0x0205U);

    memset(&rx[4], 0, 16U);
    rx[2] = 0x08U;
    rx[3] = 2U;
    rx[4] = 0x04U;
    rx[6] = 0x05U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(nv.alt_repeats[2].keycode == 0x0004U && nv.alt_repeats[2].alt_keycode == 0x0005U);
    rx[2] = 0x07U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[1] == 0x04U && tx[3] == 0x05U);
#else
    assert(tx[0] == 0xFFU);
    rx[1] = 0x0DU;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);
#endif

    memset(rx, 0, sizeof(rx));
    rx[0] = 0x0FU;
    rx[1] = 0x00U;
    rx[2] = 0x00U;
    rx[3] = 3U;
    rx[4] = 'H';
    rx[5] = 'i';
    rx[6] = 0U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(nv.macro_buf[0] == 'H' && nv.macro_buf[1] == 'i');

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x11U;
    rx[2] = ENABLE_VIA ? NV_HOST_VIAL : NV_HOST_VIA;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[0] == 0xFFU);
    rx[0] = 0x01U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(tx[1] == 0x00U && tx[2] == (ENABLE_VIA ? 0x0DU : 0x09U));

    rx[0] = 0xFEU;
    rx[1] = 0x08U;
    vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
    assert(!vial_hid_is_unlocked_at(view.uptime_ms));
}

static void test_vial_hid_fuzz(void) {
    mtkb60ble_nv_config_t nv;
    power_save_ctx_t pwr;
    vial_telemetry_view_t view;
    vial_actions_t act;
    uint8_t rx[32];
    uint8_t tx[32];
    uint32_t seed = 0x6D2B79F5UL;
    uint32_t iter;
    uint8_t b;

    flash_store_fill_defaults(&nv);
    memset(&pwr, 0, sizeof(pwr));
    memset(&view, 0, sizeof(view));
    vial_hid_init();

    for (iter = 0U; iter < 10000UL; ++iter) {
        for (b = 0U; b < 32U; ++b) {
            seed ^= seed << 13U;
            seed ^= seed >> 17U;
            seed ^= seed << 5U;
            rx[b] = (uint8_t)(seed & 0xFFU);
        }
        view.uptime_ms += 10UL;
        vial_hid_process_packet(rx, tx, &nv, &pwr, &view, &act);
        if (act.req_ble_cmd) {
            assert(act.ble_cmd != 0x0EU);
        }
        if (act.req_bootloader || act.req_reboot || act.req_factory_reset) {
            assert(vial_hid_is_unlocked_at(view.uptime_ms));
        }
    }
}

static uint32_t s_integ_usb_wake_calls = 0UL;
static uint32_t s_integ_flush_usb = 0UL;
static uint32_t s_integ_flush_ble = 0UL;
static uint32_t s_integ_all_up_usb = 0UL;
static uint32_t s_integ_all_up_ble = 0UL;
static bool s_integ_usb_clock_ble_clears_otg = false;
static uint32_t s_integ_usb_clock_off_calls = 0UL;
static uint32_t s_integ_wake_seq[8];
static uint8_t s_integ_wake_idx = 0U;
static uint8_t s_integ_wake_len = 0U;
static adc_batt_state_t s_integ_batt;
static ble_bridge_state_t s_integ_ble;

static bool integ_set_usb_clock(bool usb_48mhz) {
    if (usb_48mhz) {
        return clock_enter_usb_48mhz();
    }
    clock_init_hsi_16mhz();
    s_integ_usb_clock_ble_clears_otg = false;
    s_integ_usb_clock_off_calls++;
    return true;
}

static uint32_t integ_stop_masked(
    bool arm_rtc,
    uint16_t sec,
    bool uart_wake,
    bool vbus_high,
    uint8_t rm,
    uint16_t cm
) {
    led_set_raw(false, false);
    if (s_integ_wake_idx < s_integ_wake_len) {
        rtc_lpm_test_set_wake_result(s_integ_wake_seq[s_integ_wake_idx++]);
    }
    return lpm_enter_stop_masked_vbus(arm_rtc, sec, uart_wake, vbus_high, rm, cm);
}

static uint32_t integ_stop_ms(uint16_t wakeup_ms, bool vbus_high, uint8_t rm, uint16_t cm) {
    led_set_raw(false, false);
    return lpm_enter_stop_ms_vbus(wakeup_ms, vbus_high, rm, cm);
}

static uint32_t integ_stop_usb_suspend(void) {
    led_set_raw(false, false);
    return lpm_enter_usb_suspend_stop();
}

static void integ_usb_remote_wakeup(void) {
    s_integ_usb_wake_calls++;
}

static void integ_flush_outgoing(bool was_usb) {
    if (was_usb) {
        s_integ_flush_usb++;
        usb_hid_flush_empty(false);
    } else {
        s_integ_flush_ble++;
        ble_bridge_flush_empty();
    }
}

static void integ_send_all_up(bool is_usb) {
    if (is_usb) {
        s_integ_all_up_usb++;
        usb_hid_flush_empty(false);
    } else {
        s_integ_all_up_ble++;
        ble_bridge_flush_empty();
    }
}

static void integ_send_battery(void) {
    (void)ble_bridge_send_battery(s_integ_batt.pct);
}

static bool integ_read_vbus_debounced(void) {
    return gpio_read(PIN_VBUS_DET);
}

static bool integ_check_unlock(uint32_t debounce_ms) {
    (void)debounce_ms;
    return false;
}

static void integ_on_reconnect(void) {
    ble_bridge_reconnect_begin(&s_integ_ble, millis(), 1200U);
}

static void integ_accum_coulomb(uint8_t tier, uint32_t dt_ms) {
    adc_batt_accumulate_state(&s_integ_batt, tier, dt_ms);
}

static void test_uart_ble_driver(void) {
    uint8_t rx_in[20];
    uint8_t last_rx[16];
    uint8_t b;
    uint16_t i;

    assert(uart_ble_calc_brr(16000000UL) == 139UL);
    assert(uart_ble_calc_brr(48000000UL) == 417UL);
    assert(uart_ble_calc_brr(0UL) == 139UL);
    assert(UART_BLE_WAKE_IDLE_MS == 10UL);
    assert(UART_BLE_WAKE_IDLE_MS + 10UL <= 20UL);

    gpio_test_reset();
    uart_ble_test_reset();
    clock_test_set_millis(100UL);
    clock_init_hsi_16mhz();
    assert(uart_ble_test_get_pclk() == 16000000UL);

    uart_ble_init(16000000UL);
    assert(!uart_ble_test_is_gated());
    assert(gpio_test_get_mode(PIN_UART_TX) == GPIO_MODE_AF);
    assert(clock_enter_usb_48mhz());
    assert(uart_ble_test_get_pclk() == 48000000UL);
    clock_init_hsi_16mhz();
    assert(uart_ble_test_get_pclk() == 16000000UL);

    uart_ble_set_clock_gate(false);
    assert(uart_ble_test_is_gated());
    assert(gpio_test_get_mode(PIN_UART_TX) == GPIO_MODE_OUT && gpio_test_get_out(PIN_UART_TX) && gpio_read(PIN_UART_TX));
    b = 0x55U;
    assert(!uart_ble_write(&b, 1U));
    uart_ble_set_clock_gate(true);
    assert(!uart_ble_test_is_gated());
    assert(gpio_test_get_mode(PIN_UART_TX) == GPIO_MODE_AF);
    assert(uart_ble_write(&b, 1U));
    assert(uart_ble_test_wake_count() == 1UL);
    assert(uart_ble_test_take_tx(&b, 1U) == 1U && b == 0xFFU);
    assert(uart_ble_test_take_tx(&b, 1U) == 1U && b == 0x55U);

    uart_ble_test_set_tx_busy(true);
    assert(uart_ble_tx_busy());
    uart_ble_flush_tx();
    assert(!uart_ble_tx_busy());

    for (i = 0U; i < 20U; ++i) {
        rx_in[i] = (uint8_t)(0x20U + i);
    }
    uart_ble_test_inject_rx(rx_in, 20U);
    assert(uart_ble_rx_available() == 20U && uart_ble_rx_total() == 20UL);
    assert(uart_ble_get_last_rx(last_rx) == 16U);
    assert(last_rx[0] == 0x24U && last_rx[15] == 0x33U);
    for (i = 0U; i < 20U; ++i) {
        assert(uart_ble_read_byte(&b) && b == rx_in[i]);
    }
    assert(!uart_ble_read_byte(&b) && uart_ble_rx_available() == 0U);

    wk_pin_init();
    assert(!wk_pin_is_high() && !gpio_test_get_out(PIN_WK_PIN));
    wk_pin_sleep_edge(50UL);
    assert(millis() == 152UL && !wk_pin_is_high() && uart_ble_test_sleep_edge_count() == 1UL);
    wk_pin_set(true);
    assert(wk_pin_is_high() && gpio_test_get_out(PIN_WK_PIN));
    wk_pin_sleep_edge(50UL);
    assert(millis() == 152UL && !wk_pin_is_high() && uart_ble_test_sleep_edge_count() == 2UL);

    {
        uint8_t big64[64];

        memset(big64, 0x01, sizeof(big64));
        assert(!uart_ble_write(big64, 64U));

        assert(uart_ble_write(big64, 5U));
        assert(uart_ble_tx_busy());
        assert(clock_enter_usb_48mhz());
        assert(uart_ble_test_last_flush_mhz() == 16UL && !uart_ble_tx_busy());
        assert(uart_ble_test_take_tx(rx_in, 16U) == 6U && rx_in[0] == 0xFFU);

        assert(uart_ble_write(big64, 5U));
        clock_init_hsi_16mhz();
        assert(uart_ble_test_last_flush_mhz() == 48UL && !uart_ble_tx_busy());
        assert(uart_ble_test_take_tx(rx_in, 16U) == 5U);

        uart_ble_test_set_tx_stall(true);
        assert(uart_ble_write(big64, 44U));
        assert(!uart_ble_write(big64, 21U));
        uart_ble_test_set_tx_stall(false);
        assert(uart_ble_write(big64, 21U));
        (void)uart_ble_test_take_tx(rx_in, 20U);

        uart_ble_test_set_tx_busy(true);
        wk_pin_set(true);
        wk_pin_sleep_edge(50UL);
        assert(!uart_ble_tx_busy());
    }
}

static void test_stop_exit_forces_uart_wake(void) {
    uint8_t b = 0x55U;
    uint8_t tx[8];
    uint16_t n;
    uint32_t wakes;
    uint32_t t0;
    uint32_t calls;

    gpio_test_reset();
    uart_ble_test_reset();
    clock_test_set_millis(3000UL);
    uart_ble_init(16000000UL);
    rtc_lpm_test_set_precheck(false, false);
    rtc_lpm_test_set_ready(true);
    rtc_lpm_test_set_wake_result(WAKE_SRC_KEY);

    assert(uart_ble_write(&b, 1U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 2U && tx[0] == 0xFFU && tx[1] == 0x55U);
    assert(uart_ble_write(&b, 1U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 1U && tx[0] == 0x55U);

    wakes = uart_ble_test_wake_count();
    t0 = millis();
    calls = rtc_lpm_test_get_stop_calls();
    assert(lpm_enter_stop_ms(40U, 0x1BU, 0x7FFFU) == WAKE_SRC_KEY);
    assert(rtc_lpm_test_get_stop_calls() == calls + 1UL && millis() == t0);
    assert(uart_ble_write(&b, 1U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 2U && tx[0] == 0xFFU && tx[1] == 0x55U);
    assert(uart_ble_test_wake_count() == wakes + 1UL);

    assert(uart_ble_write(&b, 1U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 1U && tx[0] == 0x55U);

    wakes = uart_ble_test_wake_count();
    calls = rtc_lpm_test_get_stop_calls();
    assert(lpm_enter_stop(true, 300U, false) == WAKE_SRC_KEY);
    assert(rtc_lpm_test_get_stop_calls() == calls + 1UL);
    assert(uart_ble_write(&b, 1U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 2U && tx[0] == 0xFFU && uart_ble_test_wake_count() == wakes + 1UL);
}

static void test_ble_wake_and_query_gate(void) {
    ble_bridge_state_t st;
    uint8_t tx[32];
    uint16_t n;
    uint32_t wakes;

    gpio_test_reset();
    uart_ble_test_reset();
    clock_test_set_millis(1000UL);
    uart_ble_init(16000000UL);
    ble_bridge_init(&st);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));

    assert(ble_bridge_send_battery(50U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 6U && tx[0] == 0xFFU && tx[1] == 0xFDU && tx[2] == 0x0DU && tx[3] == 50U && tx[5] == 0xFFU);
    assert(uart_ble_test_wake_count() == 1UL);

    clock_test_set_millis(1010UL);
    assert(ble_bridge_send_battery(50U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 5U && tx[0] == 0xFDU && tx[1] == 0x0DU && tx[2] == 50U && tx[4] == 0xFFU);
    assert(uart_ble_test_wake_count() == 1UL);

    clock_test_set_millis(1040UL);
    assert(ble_bridge_send_battery(50U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 6U && tx[0] == 0xFFU && uart_ble_test_wake_count() == 2UL);

    clock_test_set_millis(1042UL);
    ble_bridge_request_query(&st);
    assert(!ble_bridge_query_pump(&st, 1042UL, false) && !st.query_pending);
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    ble_bridge_request_query(&st);
    assert(ble_bridge_query_pump(&st, 1042UL, true) && !st.query_pending && st.query_sent);
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 5U && tx[0] == 0xFDU && tx[1] == 0x10U && tx[2] == 0x00U && tx[3] == 0x00U && tx[4] == 0xFFU);

    ble_bridge_request_query(&st);
    clock_test_set_millis(1500UL);
    assert(!ble_bridge_query_pump(&st, 1500UL, true) && st.query_pending);
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
    clock_test_set_millis(2041UL);
    assert(!ble_bridge_query_pump(&st, 2041UL, true) && st.query_pending);
    clock_test_set_millis(2042UL);
    wakes = uart_ble_test_wake_count();
    assert(ble_bridge_query_pump(&st, 2042UL, true) && !st.query_pending);
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 6U && tx[0] == 0xFFU && tx[1] == 0xFDU && tx[2] == 0x10U && tx[3] == 0x00U && tx[4] == 0x00U && tx[5] == 0xFFU);
    assert(uart_ble_test_wake_count() == wakes + 1UL);

    uart_ble_set_clock_gate(false);
    uart_ble_set_clock_gate(true);
    wakes = uart_ble_test_wake_count();
    assert(ble_bridge_send_battery(40U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 6U && tx[0] == 0xFFU && tx[3] == 40U);
    assert(uart_ble_test_wake_count() == wakes + 1UL);
}

static void test_rf24_window_pure(void) {
    power_save_rf24_window_t w;
    power_save_rf24_action_t act;

    memset(&w, 0, sizeof(w));
    power_save_rf24_window_open(&w, true, TRANSPORT_FORCE_USB, 1000UL);
    assert(w.pending && w.forced && w.prev == TRANSPORT_FORCE_USB && w.start_ms == 1000UL);
    act = power_save_rf24_window_poll(&w, true, 1100UL);
    assert(!act.failed && !act.restore && !w.pending);
    act = power_save_rf24_window_poll(&w, false, 9000UL);
    assert(!act.failed && !act.restore && !w.pending);

    power_save_rf24_window_open(&w, true, TRANSPORT_AUTO, 1000UL);
    act = power_save_rf24_window_poll(&w, false, 1000UL + POWER_SAVE_RF24_REPLY_MS - 1UL);
    assert(!act.failed && !act.restore && w.pending);
    act = power_save_rf24_window_poll(&w, false, 1000UL + POWER_SAVE_RF24_REPLY_MS);
    assert(act.failed && act.restore && act.to == TRANSPORT_AUTO && !w.pending);

    power_save_rf24_window_open(&w, false, TRANSPORT_FORCE_USB, 0UL);
    act = power_save_rf24_window_poll(&w, false, POWER_SAVE_RF24_REPLY_MS);
    assert(act.failed && !act.restore && act.to == TRANSPORT_FORCE_USB && !w.pending);

    power_save_rf24_window_open(&w, true, TRANSPORT_AUTO, 0UL);
    power_save_rf24_window_cancel(&w);
    assert(!w.pending);
    act = power_save_rf24_window_poll(&w, false, 5000UL);
    assert(!act.failed && !act.restore && !w.pending);

    power_save_rf24_window_open(&w, true, TRANSPORT_AUTO, 0UL);
    power_save_rf24_window_open(&w, true, TRANSPORT_FORCE_BLE, 200UL);
    assert(w.prev == TRANSPORT_AUTO && w.forced && w.pending);
    act = power_save_rf24_window_poll(&w, false, 200UL + POWER_SAVE_RF24_REPLY_MS);
    assert(act.failed && act.restore && act.to == TRANSPORT_AUTO && !w.pending);

    power_save_rf24_window_open(&w, true, TRANSPORT_AUTO, 0UL);
    act = power_save_rf24_window_poll(&w, false, POWER_SAVE_RF24_REPLY_MS);
    assert(act.failed && act.restore);
    act = power_save_rf24_window_poll(&w, true, POWER_SAVE_RF24_REPLY_MS + 100UL);
    assert(!act.failed && !act.restore && act.to == TRANSPORT_AUTO && !w.pending);

    power_save_rf24_window_open(&w, true, TRANSPORT_FORCE_USB, 0UL);
    act = power_save_rf24_window_poll(&w, true, 10UL);
    assert(!act.failed && !act.restore && !w.pending);
    act = power_save_rf24_window_poll(&w, false, POWER_SAVE_RF24_REPLY_MS + 10UL);
    assert(!act.failed && !act.restore && !w.pending);
}

static void test_rf24_mode_protocol(void) {
    static const uint8_t rf24_frame[11] = { 0xFDU, 0x05U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xFFU };
    static const uint8_t ack_2_4g[4] = { 0xFDU, 0x03U, 0x03U, 0xFFU };
    static const uint8_t ch_0[4] = { 0xFDU, 0x03U, 0x00U, 0xFFU };
    static const uint8_t ch_2[4] = { 0xFDU, 0x03U, 0x02U, 0xFFU };
    static const uint8_t ch_4[4] = { 0xFDU, 0x03U, 0x04U, 0xFFU };
    static const uint8_t key_a_down[11] = { 0xFDU, 0x00U, 0x00U, 0x00U, 0x04U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0xFFU };
    static const uint8_t zero_keys[6] = { 0x04U, 0U, 0U, 0U, 0U, 0U };
    ble_bridge_state_t st;
    ble_rx_event_t ev;
    uint8_t tx[32];
    uint16_t n;

    uart_ble_test_reset();
    uart_ble_init(16000000UL);
    uart_ble_set_clock_gate(true);
    ble_bridge_init(&st);
    assert(ble_bridge_send_rf24_mode());
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n >= 11U && memcmp(&tx[n - 11U], rf24_frame, 11U) == 0);
    assert(!ble_bridge_send_cmd(0x05U) && !ble_bridge_send_cmd(0x0EU));
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    uart_ble_test_inject_rx(ack_2_4g, 4U);
    assert(ble_bridge_poll_rx(&st, &ev) && ev.rf24_ack && ev.ble_status_hint);
    assert(ev.ble_channel == 0U && st.ble_channel == 0U && st.rf24_mode && st.link_confirmed);

    uart_ble_test_inject_rx(ch_2, 4U);
    assert(ble_bridge_poll_rx(&st, &ev) && !ev.rf24_ack && !ev.ble_status_hint);
    assert(ev.ble_channel == 2U && st.ble_channel == 2U && !st.rf24_mode);

    uart_ble_test_inject_rx(ack_2_4g, 4U);
    assert(ble_bridge_poll_rx(&st, &ev) && ev.rf24_ack && st.rf24_mode);
    uart_ble_test_inject_rx(ch_0, 4U);
    assert(ble_bridge_poll_rx(&st, &ev) && !ev.rf24_ack && ev.ble_channel == 0U && !st.rf24_mode);
    uart_ble_test_inject_rx(ch_4, 4U);
    assert(ble_bridge_poll_rx(&st, &ev) && !ev.rf24_ack && ev.ble_channel == 4U && st.ble_channel == 4U);

    ble_bridge_set_rf24_mode(&st, true);
    assert(ble_bridge_rf24_mode(&st));
    ble_bridge_set_rf24_mode(&st, false);
    assert(!ble_bridge_rf24_mode(&st));

    ble_bridge_init(&st);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    ble_bridge_reconnect_begin(&st, 1000UL, 1200U);
    ble_bridge_queue_push_report(&st, 0U, zero_keys, 0U, 0U);
    assert(ble_bridge_is_reconnecting(&st) && ble_bridge_queue_len(&st) == 1U);
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
    uart_ble_test_inject_rx(ack_2_4g, 4U);
    assert(ble_bridge_poll_rx(&st, &ev) && ev.ble_status_hint);
    assert(!ble_bridge_queue_pump(&st, 1010UL, ev.ble_status_hint));
    assert(!ble_bridge_is_reconnecting(&st) && ble_bridge_queue_len(&st) == 0U);
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n >= 11U && memcmp(&tx[n - 11U], key_a_down, 11U) == 0);
}

static void test_ble_bridge_protocol_and_fifo(void) {
    ble_bridge_state_t st;
    ble_rx_event_t ev;
    uint8_t tx[256];
    uint16_t cmd;
    uint16_t n;
    uint8_t keys[6] = { 0 };
    uint8_t i;

    uart_ble_test_reset();
    uart_ble_init(16000000UL);
    ble_bridge_init(&st);

    keys[0] = 0x04U;
    keys[1] = 0x05U;
    assert(ble_bridge_send_keyboard(0x02U, keys));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 12U && tx[0] == 0xFFU && tx[1] == 0xFDU && tx[2] == 0x00U && tx[3] == 0x02U && tx[4] == 0x00U);
    assert(tx[5] == 0x04U && tx[6] == 0x05U && tx[10] == 0x00U && tx[11] == 0xFFU);

    assert(ble_bridge_send_consumer(0x00E9U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 5U && tx[0] == 0xFDU && tx[1] == 0x0BU && tx[2] == 0xE9U && tx[3] == 0x00U && tx[4] == 0xFFU);

    assert(ble_bridge_send_system(0x0081U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 5U && tx[0] == 0xFDU && tx[1] == 0x0CU && tx[2] == 0x81U && tx[3] == 0x00U && tx[4] == 0xFFU);

    assert(ble_bridge_send_battery(150U));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 5U && tx[0] == 0xFDU && tx[1] == 0x0DU && tx[2] == 100U && tx[4] == 0xFFU);
    assert(ble_bridge_tx_frames() == 4UL);

    for (cmd = 0U; cmd <= 0xFFU; ++cmd) {
        bool allow = (cmd == 0x04U || cmd == 0x07U || cmd == 0x08U || cmd == 0x09U || cmd == 0x0AU || cmd == 0x11U);
        bool ok = ble_bridge_send_cmd((uint8_t)cmd);
        assert(ok == allow);
        n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
        if (allow) {
            assert(n == 11U && tx[0] == 0xFDU && tx[1] == (uint8_t)cmd && tx[2] == 0x01U && tx[10] == 0xFFU);
        } else {
            assert(n == 0U);
        }
    }

    {
        mtkb60ble_nv_config_t nv_fuzz;
        keymap_state_t km_fuzz;
        keymap_output_t out_fuzz;
        uint16_t mat_fuzz[MATRIX_ROWS] = { 0 };
        uint8_t bad_keys[6] = { 0xFDU, 0x0EU, 0xFEU, 0xFFU, 0x01U, 0xA5U };
        uint32_t seed = 0x13572468UL;
        uint32_t iter;

        assert(ble_bridge_send_keyboard(0xFDU, bad_keys));
        n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
        assert(n == 11U && tx[0] == 0xFDU && tx[1] == 0x00U && tx[2] < 0xFDU);
        assert(tx[4] == 0x00U && tx[5] == 0x0EU && tx[6] == 0x00U && tx[7] == 0x00U);
        assert(tx[8] == 0x01U && tx[9] == 0x00U && tx[10] == 0xFFU);

        assert(!ble_bridge_send_consumer(0xFFFDU));
        assert(!ble_bridge_send_consumer(0x01FDU));
        assert(!ble_bridge_send_consumer(0x0300U));
        assert(!ble_bridge_send_system(0x00FDU));
        assert(!ble_bridge_send_system(0x00B8U));
        assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

        flash_store_fill_defaults(&nv_fuzz);
        nv_fuzz.keymap[0][0][0] = (uint16_t)(QK_MODS_MIN | 0x02FDU);
        nv_fuzz.keymap[0][0][1] = 0x000EU;
        keymap_state_init(&km_fuzz);
        mat_fuzz[0] = 0x0003U;
        keymap_process_matrix(&nv_fuzz, mat_fuzz, 10UL, &km_fuzz, &out_fuzz);
        assert((out_fuzz.mods & 0x02U) != 0U && out_fuzz.keys[0] == 0x0EU && out_fuzz.keys[1] == 0x00U);
        assert(ble_bridge_send_keyboard(out_fuzz.mods, out_fuzz.keys));
        n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
        assert(n == 11U && tx[0] == 0xFDU && tx[1] == 0x00U && tx[10] == 0xFFU);
        for (i = 1U; i < 10U; ++i) {
            assert(tx[i] < 0xFDU);
        }

        for (iter = 0UL; iter < 100000UL; ++iter) {
            uint8_t fkeys[6];
            uint8_t kind;
            uint16_t k;

            seed = seed * 1664525UL + 1013904223UL;
            kind = (uint8_t)(seed % 5U);
            if (kind == 0U) {
                uint8_t fmods = (uint8_t)(seed >> 24U);
                for (i = 0U; i < 6U; ++i) {
                    seed = seed * 1664525UL + 1013904223UL;
                    fkeys[i] = (uint8_t)(seed >> 24U);
                }
                assert(ble_bridge_send_keyboard(fmods, fkeys));
            } else if (kind == 1U) {
                (void)ble_bridge_send_consumer((uint16_t)(seed & 0xFFFFUL));
            } else if (kind == 2U) {
                (void)ble_bridge_send_system((uint16_t)(seed & 0xFFFFUL));
            } else if (kind == 3U) {
                assert(ble_bridge_send_battery((uint8_t)(seed >> 24U)));
            } else {
                (void)ble_bridge_send_cmd((uint8_t)(seed >> 24U));
            }
            n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
            if (n > 0U) {
                assert(n >= 5U && tx[0] == 0xFDU && tx[n - 1U] == 0xFFU);
                for (k = 1U; (uint16_t)(k + 1U) < n; ++k) {
                    assert(tx[k] < 0xFDU);
                    assert(!(tx[k] == 0xFDU && tx[k + 1U] == 0x0EU));
                }
            }
        }
    }

    {
        uint8_t r1[4];
        uint8_t r2[8];
        uint8_t r3[2];
        uint8_t bad[4];

        r1[0] = 0xFDU;
        r1[1] = 0x01U;
        r1[2] = 0x01U;
        r1[3] = 0xFFU;
        uart_ble_test_inject_rx(r1, 4U);
        assert(ble_bridge_poll_rx(&st, &ev) && ev.caps_changed && ev.caps_on && ble_bridge_caps_on(&st));
        {
            uint8_t stock_off[4] = { 0xFDU, 0x01U, 0x02U, 0xFFU };
            uint8_t legacy_off[2] = { 0x01U, 0x02U };
            uint8_t legacy_on[2] = { 0x01U, 0x01U };

            uart_ble_test_inject_rx(stock_off, 4U);
            assert(ble_bridge_poll_rx(&st, &ev) && ev.caps_changed && !ev.caps_on && !ble_bridge_caps_on(&st));
            uart_ble_test_inject_rx(r1, 4U);
            assert(ble_bridge_poll_rx(&st, &ev) && ev.caps_changed && ev.caps_on);
            uart_ble_test_inject_rx(legacy_off, 2U);
            assert(!ble_bridge_poll_rx(&st, &ev) && ble_bridge_caps_on(&st));
            uart_ble_test_inject_rx(stock_off, 4U);
            assert(ble_bridge_poll_rx(&st, &ev) && ev.caps_changed && !ev.caps_on);
            uart_ble_test_inject_rx(legacy_on, 2U);
            assert(!ble_bridge_poll_rx(&st, &ev) && !ble_bridge_caps_on(&st));
        }

        uart_ble_test_inject_rx(r1, 4U);
        assert(ble_bridge_poll_rx(&st, &ev) && ble_bridge_caps_on(&st));

        r2[0] = 0x99U;
        r2[1] = 0xFDU;
        r2[2] = 0x01U;
        r2[3] = 0xFDU;
        r2[4] = 0x03U;
        r2[5] = 0x02U;
        r2[6] = 0xFFU;
        r2[7] = 0x00U;
        uart_ble_test_inject_rx(r2, 8U);
        assert(ble_bridge_poll_rx(&st, &ev) && !ev.caps_changed && ble_bridge_caps_on(&st) && !ev.ble_status_hint && ev.ble_channel == 2U);
        assert(st.rx_resyncs == 1UL);

        {
            uint8_t stock_off[4] = { 0xFDU, 0x01U, 0x02U, 0xFFU };
            uint8_t rmode1[4] = { 0xFDU, 0x03U, 0x01U, 0xFFU };
            uint8_t rmode4[4] = { 0xFDU, 0x03U, 0x04U, 0xFFU };
            uint8_t link0[4] = { 0xFDU, 0x02U, 0x00U, 0xFFU };
            uint8_t held_k[6] = { 0x04U, 0U, 0U, 0U, 0U, 0U };

            uart_ble_test_inject_rx(stock_off, 4U);
            assert(ble_bridge_poll_rx(&st, &ev) && ev.caps_changed && !ev.caps_on && !ble_bridge_caps_on(&st));
            st.link_confirmed = false;
            ble_bridge_reconnect_begin(&st, 1000UL, 1200U);
            ble_bridge_queue_push_report(&st, 0U, held_k, 0U, 0U);
            uart_ble_test_inject_rx(rmode1, 4U);
            assert(ble_bridge_poll_rx(&st, &ev) && !ev.caps_changed && !ble_bridge_caps_on(&st) && !ev.ble_status_hint && ev.ble_channel == 1U && !st.link_confirmed);
            assert(ble_bridge_queue_pump(&st, 1100UL, ev.ble_status_hint));
            assert(ble_bridge_is_reconnecting(&st) && !st.link_confirmed && ble_bridge_queue_len(&st) == 1U);
            uart_ble_test_inject_rx(rmode4, 4U);
            assert(ble_bridge_poll_rx(&st, &ev) && !ev.caps_changed && !ble_bridge_caps_on(&st) && !ev.ble_status_hint && ev.ble_channel == 4U && !st.link_confirmed);
            assert(ble_bridge_queue_pump(&st, 1200UL, ev.ble_status_hint));
            assert(ble_bridge_is_reconnecting(&st) && !st.link_confirmed && ble_bridge_queue_len(&st) == 1U);
            uart_ble_test_inject_rx(link0, 4U);
            assert(ble_bridge_poll_rx(&st, &ev) && ev.ble_status_hint && ev.ble_channel == 0U && st.link_confirmed);
            assert(!ble_bridge_queue_pump(&st, 1210UL, ev.ble_status_hint));
            assert(!ble_bridge_is_reconnecting(&st) && ble_bridge_queue_len(&st) == 0U);
            assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 11U && tx[0] == 0xFDU && tx[1] == 0x00U && tx[4] == 0x04U && tx[10] == 0xFFU);
        }

        r3[0] = 0x02U;
        r3[1] = 0x01U;
        uart_ble_test_inject_rx(r3, 2U);
        assert(!ble_bridge_poll_rx(&st, &ev) && !ev.ble_status_hint);

        {
            uint8_t bad_l1[2] = { 0x01U, 0xFFU };
            uint8_t bad_l2[2] = { 0x02U, 0x55U };
            uint8_t bad_l3[2] = { 0x02U, 0xFFU };
            uint8_t bad_f1[4] = { 0xFDU, 0x01U, 0x05U, 0xFFU };
            uint8_t bad_l4[2] = { 0x02U, 0x04U };
            uint8_t ok_f2[4] = { 0xFDU, 0x02U, 0x04U, 0xFFU };

            uart_ble_test_inject_rx(bad_l1, 2U);
            assert(!ble_bridge_poll_rx(&st, &ev) && !ble_bridge_caps_on(&st));
            uart_ble_test_inject_rx(bad_l2, 2U);
            assert(!ble_bridge_poll_rx(&st, &ev));
            uart_ble_test_inject_rx(bad_l3, 2U);
            assert(!ble_bridge_poll_rx(&st, &ev));
            uart_ble_test_inject_rx(bad_f1, 4U);
            assert(!ble_bridge_poll_rx(&st, &ev));
            uart_ble_test_inject_rx(bad_l4, 2U);
            assert(!ble_bridge_poll_rx(&st, &ev));
            uart_ble_test_inject_rx(ok_f2, 4U);
            assert(ble_bridge_poll_rx(&st, &ev) && ev.ble_status_hint && ev.ble_channel == 4U && st.link_confirmed);
        }

        bad[0] = 0xFDU;
        bad[1] = 0x01U;
        bad[2] = 0x01U;
        bad[3] = 0x55U;
        uart_ble_test_inject_rx(bad, 4U);
        assert(!ble_bridge_poll_rx(&st, &ev) && !ble_bridge_caps_on(&st));
    }

    ble_bridge_reconnect_begin(&st, 1000UL, 1200U);
    memset(keys, 0, sizeof(keys));
    keys[0] = 0x04U;
    ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
    keys[0] = 0U;
    ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
    keys[0] = 0x05U;
    ble_bridge_queue_push_report(&st, 0U, keys, 0x00E9U, 0U);
    assert(ble_bridge_queue_len(&st) == 4U);
    assert(ble_bridge_queue_pump(&st, 1100UL, false));
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);

    {
        uint32_t t = 1150UL;
        uint8_t all[64];
        uint16_t total = 0U;
        uint16_t chunk;

        assert(ble_bridge_queue_pump(&st, t, true));
        chunk = uart_ble_test_take_tx(&all[total], (uint16_t)(sizeof(all) - total));
        assert(chunk == 11U);
        total = (uint16_t)(total + chunk);
        assert(ble_bridge_queue_pump(&st, t + 5UL, true));
        assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
        t += BLE_RECONNECT_PACE_MS;
        while (ble_bridge_queue_pump(&st, t, true)) {
            chunk = uart_ble_test_take_tx(&all[total], (uint16_t)(sizeof(all) - total));
            total = (uint16_t)(total + chunk);
            t += BLE_RECONNECT_PACE_MS;
        }
        chunk = uart_ble_test_take_tx(&all[total], (uint16_t)(sizeof(all) - total));
        total = (uint16_t)(total + chunk);
        assert(!ble_bridge_is_reconnecting(&st));
        assert(total == 38U);
        assert(all[4] == 0x04U);
        assert(all[15] == 0x00U);
        assert(all[26] == 0x05U);
        assert(all[34] == 0x0BU && all[35] == 0xE9U);
    }

    ble_bridge_reconnect_begin(&st, 2000UL, 1200U);
    for (i = 0U; i < 18U; ++i) {
        keys[0] = (uint8_t)(0x04U + i);
        ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
        keys[0] = 0U;
        ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
    }
    assert(st.overflow_drops > 0UL && ble_bridge_queue_len(&st) <= BLE_BRIDGE_FIFO_CAP);
    assert(st.q[st.q_len - 1U].type == BLE_EV_KEY_UP && st.q[st.q_len - 1U].code == 0x15U);

    ble_bridge_reconnect_begin(&st, 3000UL, 1200U);
    for (i = 0U; i < 32U; ++i) {
        memset(keys, 0, sizeof(keys));
        keys[0] = (uint8_t)(0x04U + i);
        ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
        if (i < 31U) {
            st.shadow_keys[0] = 0U;
        }
    }
    assert(ble_bridge_queue_len(&st) == 32U);
    memset(keys, 0, sizeof(keys));
    ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
    assert(st.q[st.q_len - 1U].type == BLE_EV_KEY_UP && st.q[st.q_len - 1U].code == 0x23U);

    ble_bridge_reconnect_begin(&st, 4000UL, 1200U);
    keys[0] = 0x06U;
    ble_bridge_queue_push_report(&st, 0U, keys, 0x00E9U, 0U);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(!ble_bridge_queue_pump(&st, 7000UL, false));
    assert(st.timeout_flushes == 1UL && !ble_bridge_is_reconnecting(&st));
    n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(n == 21U && tx[1] == 0x00U && tx[4] == 0x00U && tx[12] == 0x0BU && tx[13] == 0x00U && tx[17] == 0x0CU && tx[18] == 0x00U);

    ble_bridge_reconnect_begin(&st, 5000UL, 1200U);
    memset(keys, 0, sizeof(keys));
    for (i = 0U; i < 3U; ++i) {
        keys[0] = (uint8_t)(0x0AU + i);
        ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
        keys[0] = 0U;
        ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
    }
    assert(ble_bridge_queue_len(&st) == 6U);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    {
        uint32_t t = 8000UL;
        uint8_t all[128];
        uint16_t total = 0U;
        uint16_t chunk;

        assert(ble_bridge_queue_pump(&st, t, true));
        chunk = uart_ble_test_take_tx(&all[total], (uint16_t)(sizeof(all) - total));
        assert(chunk == 11U && ble_bridge_queue_len(&st) == 5U);
        total = (uint16_t)(total + chunk);
        t += BLE_RECONNECT_PACE_MS;
        while (ble_bridge_queue_pump(&st, t, true)) {
            chunk = uart_ble_test_take_tx(&all[total], (uint16_t)(sizeof(all) - total));
            total = (uint16_t)(total + chunk);
            t += BLE_RECONNECT_PACE_MS;
        }
        chunk = uart_ble_test_take_tx(&all[total], (uint16_t)(sizeof(all) - total));
        total = (uint16_t)(total + chunk);
        assert(st.timeout_flushes == 1UL && !ble_bridge_is_reconnecting(&st));
        assert(total == 66U && all[4] == 0x0AU && all[15] == 0x00U && all[26] == 0x0BU && all[37] == 0x00U && all[48] == 0x0CU && all[59] == 0x00U);
    }

    {
        keymap_output_t last_out;
        keymap_output_t eff;
        uint32_t tf_before = st.timeout_flushes;

        memset(&eff, 0, sizeof(eff));
        eff.keys[0] = 0x04U;
        ble_bridge_reconnect_begin(&st, 9000UL, 1200U);
        ble_bridge_queue_push_report(&st, eff.mods, eff.keys, 0U, 0U);
        last_out = eff;
        (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
        assert(!ble_bridge_queue_pump(&st, 12000UL, false));
        assert(st.timeout_flushes == (tf_before + 1UL));
        if (st.timeout_flushes != tf_before) {
            memset(&last_out, 0, sizeof(last_out));
        }
        assert(memcmp(eff.keys, last_out.keys, sizeof(eff.keys)) != 0);
        assert(ble_bridge_send_keyboard(eff.mods, eff.keys));
        (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
        assert(tx[21U + 4U] == 0x04U);
    }

    {
        uint8_t last_mods = 0xFFU;
        uint8_t last_keys[6] = { 0xFFU };
        uint16_t last_cons = 0xFFFFU;
        uint16_t last_sys = 0xFFFFU;
        uint8_t fkeys[6];
        uint32_t pt = 20100UL;
        uint8_t steps;

        ble_bridge_reconnect_begin(&st, 20000UL, 1200U);
        memset(keys, 0, sizeof(keys));
        ble_bridge_queue_push_report(&st, 0x02U, keys, 0x00E9U, 0x0081U);
        for (i = 0U; i < 31U; ++i) {
            memset(fkeys, 0, sizeof(fkeys));
            fkeys[0] = (uint8_t)(0x04U + i);
            ble_bridge_queue_push_report(&st, 0x02U, fkeys, 0x00E9U, 0x0081U);
            st.shadow_keys[0] = 0U;
        }
        assert(ble_bridge_queue_len(&st) == 32U);
        ble_bridge_queue_push_report(&st, 0x00U, keys, 0x0000U, 0x0000U);
        (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
        for (steps = 0U; steps < 64U; ++steps) {
            bool more = ble_bridge_queue_pump(&st, pt, true);
            uint16_t off = 0U;
            n = uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
            while (off < n) {
                assert(tx[off] == 0xFDU);
                if (tx[off + 1U] == 0x00U) {
                    last_mods = tx[off + 2U];
                    memcpy(last_keys, &tx[off + 4U], 6U);
                    off += 11U;
                } else if (tx[off + 1U] == 0x0BU) {
                    last_cons = (uint16_t)((uint16_t)tx[off + 2U] | ((uint16_t)tx[off + 3U] << 8U));
                    off += 5U;
                } else if (tx[off + 1U] == 0x0CU) {
                    last_sys = (uint16_t)((uint16_t)tx[off + 2U] | ((uint16_t)tx[off + 3U] << 8U));
                    off += 5U;
                } else {
                    assert(false);
                }
            }
            if (!more) {
                break;
            }
            pt += BLE_RECONNECT_PACE_MS;
        }
        assert(!ble_bridge_is_reconnecting(&st));
        assert(last_mods == 0x00U && last_cons == 0x0000U && last_sys == 0x0000U);
        assert(memcmp(last_keys, keys, 6U) == 0);
    }

    {
        uint32_t tf0 = st.timeout_flushes;
        uint32_t t;

        ble_bridge_reconnect_begin(&st, 30000UL, 0U);
        memset(keys, 0, sizeof(keys));
        keys[0] = 0x04U;
        ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
        keys[0] = 0U;
        ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
        (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
        for (t = 30000UL; t < 33000UL; t += 10UL) {
            assert(ble_bridge_queue_pump(&st, t, false));
            assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
        }
        assert(!ble_bridge_queue_pump(&st, 33000UL, false));
        assert(!ble_bridge_is_reconnecting(&st) && st.timeout_flushes == (tf0 + 1UL));
        assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 21U);

        ble_bridge_reconnect_begin(&st, 40000UL, (uint16_t)BLE_RECONNECT_T_RECONNECT_MS);
        keys[0] = 0x05U;
        ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
        keys[0] = 0U;
        ble_bridge_queue_push_report(&st, 0U, keys, 0U, 0U);
        for (t = 40000UL; t < 41200UL; t += 10UL) {
            assert(ble_bridge_queue_pump(&st, t, false));
            assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
        }
        assert(ble_bridge_queue_pump(&st, 41200UL, false));
        assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 11U);
        assert(ble_bridge_queue_pump(&st, 41206UL, false));
        assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 0U);
        assert(!ble_bridge_queue_pump(&st, 41212UL, false));
        assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 11U);
        assert(!ble_bridge_is_reconnecting(&st));
    }
}

static void test_usb_hid_8slot_fifo(void) {
    uint8_t zkeys[6] = { 0 };
    uint8_t keys[6] = { 0 };
    uint8_t nkro[21] = { 0 };
    uint8_t rid = 0U;
    uint8_t len = 0U;
    uint8_t data[22];
    uint8_t last_data[22];
    uint8_t pkt[32];
    uint8_t i;

    usb_hid_fifo_init();
    usb_hid_test_set_boot_protocol(false);
    usb_hid_test_set_ready(false, false);

    for (i = 0U; i < 6U; ++i) {
        keys[0] = (uint8_t)(0x04U + i);
        usb_hid_queue_keyboard(false, 0U, keys, nkro);
        usb_hid_queue_keyboard(false, 0U, zkeys, nkro);
    }
    assert(usb_hid_tx_busy() && usb_hid_test_shared_drops() > 0UL);
    usb_hid_test_set_ready(true, true);
    memset(last_data, 0xFF, sizeof(last_data));
    while (usb_hid_tx_busy()) {
        usb_hid_pump();
    }
    while (usb_hid_test_take_shared(&rid, &len, data)) {
        assert(rid == USB_HID_REPORT_ID_6KRO && len == 8U);
        memcpy(last_data, data, sizeof(last_data));
    }
    assert(last_data[0] == 0U && last_data[2] == 0U);

    usb_hid_test_set_boot_protocol(true);
    keys[0] = 0x07U;
    usb_hid_queue_keyboard(true, 0x02U, keys, nkro);
    usb_hid_pump();
    assert(usb_hid_test_take_shared(&rid, &len, data) && rid == 0U && len == 8U && data[0] == 0x02U && data[2] == 0x07U);

    usb_hid_test_set_boot_protocol(false);
    nkro[0] = 0x10U;
    usb_hid_queue_keyboard(true, 0U, zkeys, nkro);
    usb_hid_queue_consumer(0x00E9U);
    usb_hid_queue_system(0x0081U);
    memset(pkt, 0xA5, sizeof(pkt));
    usb_hid_queue_raw(pkt);
    for (i = 0U; i < 4U; ++i) {
        usb_hid_pump();
    }
    assert(!usb_hid_tx_busy());
    assert(usb_hid_test_take_shared(&rid, &len, data) && rid == USB_HID_REPORT_ID_NKRO && len == 22U && data[1] == 0x10U);
    assert(usb_hid_test_take_shared(&rid, &len, data) && rid == USB_HID_REPORT_ID_CONS && len == 2U && data[0] == 0xE9U);
    assert(usb_hid_test_take_shared(&rid, &len, data) && rid == USB_HID_REPORT_ID_SYS && len == 2U && data[0] == 0x81U);
    assert(usb_hid_test_take_raw(pkt) && pkt[0] == 0xA5U);

    {
        uint32_t drops0;
        uint8_t pop_cnt = 0U;

        usb_hid_fifo_init();
        usb_hid_test_set_boot_protocol(false);
        usb_hid_test_set_ready(false, true);
        drops0 = usb_hid_test_shared_drops();
        memset(nkro, 0, sizeof(nkro));
        memset(keys, 0, sizeof(keys));
        for (i = 0U; i < 8U; ++i) {
            keys[0] = (uint8_t)(0x04U + i);
            usb_hid_queue_keyboard(false, 0U, keys, nkro);
        }
        assert(usb_hid_test_shared_drops() == drops0);
        keys[0] = 0x0CU;
        usb_hid_queue_keyboard(false, 0U, keys, nkro);
        assert(usb_hid_test_shared_drops() == (drops0 + 1UL));
        usb_hid_queue_keyboard(false, 0U, zkeys, nkro);
        assert(usb_hid_test_shared_drops() == (drops0 + 2UL));

        usb_hid_test_set_ready(true, true);
        while (usb_hid_tx_busy()) {
            usb_hid_pump();
        }
        while (usb_hid_test_take_shared(&rid, &len, data)) {
            assert(rid == USB_HID_REPORT_ID_6KRO && len == 8U);
            if (pop_cnt < 6U) {
                assert(data[2] == (uint8_t)(0x05U + pop_cnt));
            } else if (pop_cnt == 6U) {
                assert(data[2] == 0x0CU);
            } else {
                assert(data[0] == 0U && data[2] == 0U);
            }
            pop_cnt++;
        }
        assert(pop_cnt == 8U);

        usb_hid_fifo_init();
        usb_hid_test_set_boot_protocol(false);
        usb_hid_test_set_ready(false, true);
        memset(keys, 0, sizeof(keys));
        for (i = 0U; i < 7U; ++i) {
            keys[0] = (uint8_t)(0x04U + i);
            usb_hid_queue_keyboard(false, 0U, keys, nkro);
        }
        keys[0] = 0x0BU;
        keys[1] = 0x0CU;
        usb_hid_queue_keyboard(false, 0U, keys, nkro);
        keys[1] = 0x00U;
        usb_hid_queue_keyboard(false, 0U, keys, nkro);
        usb_hid_test_set_ready(true, true);
        memset(last_data, 0, sizeof(last_data));
        while (usb_hid_tx_busy()) {
            usb_hid_pump();
        }
        while (usb_hid_test_take_shared(&rid, &len, data)) {
            memcpy(last_data, data, sizeof(last_data));
        }
        assert(last_data[2] == 0x0BU && last_data[3] == 0x00U);

        usb_hid_fifo_init();
        usb_hid_test_set_ready(false, false);
        keys[0] = 0x04U;
        usb_hid_queue_keyboard(false, 0U, keys, nkro);
        usb_hid_queue_raw(pkt);
        assert(usb_hid_tx_busy());
        tud_umount_cb();
        assert(!usb_desc_is_mounted() && !usb_hid_tx_busy());
        usb_hid_queue_keyboard(false, 0U, keys, nkro);
        usb_hid_queue_consumer(0x00E9U);
        usb_hid_queue_system(0x0081U);
        usb_hid_queue_raw(pkt);
        assert(!usb_hid_tx_busy());
        tud_mount_cb();
        assert(usb_desc_is_mounted() && !usb_hid_tx_busy());
        usb_hid_test_set_ready(true, true);
        usb_hid_pump();
        assert(!usb_hid_test_take_shared(&rid, &len, data) && !usb_hid_test_take_raw(pkt));
    }

    {
        usb_hid_fifo_init();
        assert(usb_desc_is_mounted() && usb_desc_is_ready());
        usb_hid_test_set_boot_protocol(false);
        usb_hid_test_set_ready(false, true);
        keys[0] = 0x04U;
        usb_hid_queue_keyboard(false, 0U, keys, nkro);
        assert(usb_hid_tx_busy());

        tud_suspend_cb(true);
        assert(usb_desc_is_mounted() && !usb_desc_is_ready());
        usb_hid_flush_empty(false);
        assert(!usb_hid_tx_busy());
        usb_hid_test_set_ready(true, true);
        usb_hid_pump();
        assert(!usb_hid_test_take_shared(&rid, &len, data));

        tud_resume_cb();
        assert(usb_desc_is_ready() && usb_hid_tx_busy());
        while (usb_hid_tx_busy()) {
            usb_hid_pump();
        }
        assert(usb_hid_test_take_shared(&rid, &len, data) && rid == USB_HID_REPORT_ID_6KRO && data[2] == 0x04U);
        assert(usb_hid_test_take_shared(&rid, &len, data) && rid == USB_HID_REPORT_ID_6KRO && data[2] == 0x00U);
        while (usb_hid_test_take_shared(&rid, &len, data)) {
        }
        assert(!usb_hid_tx_busy());
    }
}

static void test_dual_mode_s1_to_s7b_integration(void) {
    power_save_ctx_t ctx;
    power_save_cfg_t cfg;
    power_save_inputs_t in;
    power_save_tick_out_t out;
    power_save_ops_t ops;
    mtkb60ble_nv_config_t nv;
    uint8_t tx[256];
    uint8_t rid = 0U;
    uint8_t len = 0U;
    uint8_t data[22];

    gpio_test_reset();
    gpio_set_unused_analog();
    clock_test_set_millis(0UL);
    clock_test_set_usb_fail(false);
    rtc_lpm_test_reset();
    uart_ble_test_reset();
    uart_ble_init(16000000UL);
    wk_pin_init();
    led_init();
    usb_hid_fifo_init();
    vial_hid_init();
    ble_bridge_init(&s_integ_ble);
    adc_batt_init(&s_integ_batt);
    adc_batt_configure_coulomb(&s_integ_batt, 1000U, 10000U, 500U, 50U, 200U, 3120U, 2950U);
    flash_store_fill_defaults(&nv);

    s_integ_usb_wake_calls = 0UL;
    s_integ_flush_usb = 0UL;
    s_integ_flush_ble = 0UL;
    s_integ_all_up_usb = 0UL;
    s_integ_all_up_ble = 0UL;
    s_integ_usb_clock_ble_clears_otg = true;
    s_integ_usb_clock_off_calls = 0UL;
    s_integ_wake_idx = 0U;
    s_integ_wake_len = 0U;

    memset(&ops, 0, sizeof(ops));
    ops.set_usb_clock = integ_set_usb_clock;
    ops.usb_start = usb_stack_start;
    ops.usb_stop = usb_stack_stop;
    ops.usb_remote_wakeup = integ_usb_remote_wakeup;
    ops.set_wk_pin = wk_pin_set;
    ops.sleep_wk_pin = wk_pin_sleep_edge;
    ops.flush_uart_tx = uart_ble_flush_tx;
    ops.delay_ms_fn = delay_ms;
    ops.flush_outgoing_reports = integ_flush_outgoing;
    ops.send_all_keys_up = integ_send_all_up;
    ops.send_battery = integ_send_battery;
    ops.stop_masked = integ_stop_masked;
    ops.stop_ms = integ_stop_ms;
    ops.stop_usb_suspend = integ_stop_usb_suspend;
    ops.get_last_stop_elapsed_ms = rtc_lpm_get_last_elapsed_ms;
    ops.read_vbus_debounced = integ_read_vbus_debounced;
    ops.recalibrate_lsi = rtc_lpm_calibrate_lsi;
    ops.check_unlock_combo = integ_check_unlock;
    ops.on_ble_reconnect_start = integ_on_reconnect;
    ops.accumulate_coulomb = integ_accum_coulomb;

    cfg.light_stop_ms = 50U;
    cfg.deep_sleep_sec = 300U;
    cfg.ble_wake_ms = 20U;
    cfg.arm_uart_rx_wake = false;

    assert(gpio_test_get_mode(PIN_USB_DM) == GPIO_MODE_ANALOG && gpio_test_get_mode(PIN_USB_DP) == GPIO_MODE_ANALOG);
    gpio_test_set_pin(PIN_VBUS_DET, false);
    power_save_init(&ctx, &cfg, false, 0UL, &ops);
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && !ctx.usb_started && wk_pin_is_high());
    assert(gpio_test_get_mode(PIN_USB_DM) == GPIO_MODE_ANALOG && gpio_test_get_mode(PIN_USB_DP) == GPIO_MODE_ANALOG);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));

    gpio_test_set_pin(PIN_VBUS_DET, true);
    power_save_init(&ctx, &cfg, true, 0UL, &ops);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && clock_sysclk_mhz() == 48UL);
    assert(uart_ble_test_get_pclk() == 48000000UL && !wk_pin_is_high() && uart_ble_test_sleep_edge_count() == 1UL);
    led_update(true, false, true, nv.led_flags, 10UL);
    assert(led_test_esc_on() && led_test_caps_on());

    power_save_toggle_manual(&ctx, &cfg, &ops);
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && ctx.override == TRANSPORT_FORCE_BLE);
    assert(ctx.usb_started && clock_sysclk_mhz() == 48UL && uart_ble_test_get_pclk() == 48000000UL);
    assert(wk_pin_is_high() && s_integ_flush_usb == 1UL);
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 6U && tx[0] == 0xFFU && tx[1] == 0xFDU && tx[2] == 0x0DU);
    while (usb_hid_test_take_shared(&rid, &len, data)) {
    }

    led_blink_pattern(0U, 0U, 0U, 0UL);
    led_set_raw(false, false);
    power_save_enter_soft_lock(&ctx, &ops);
    assert(ctx.state == PWR_STATE_SOFT_LOCK && !wk_pin_is_high() && s_integ_flush_ble == 1UL);
    assert(uart_ble_test_sleep_edge_count() == 2UL);
    led_update(true, (ctx.state != PWR_STATE_USB_ACTIVE) && (ctx.state != PWR_STATE_BLE_ACTIVE), true, nv.led_flags, 20UL);
    assert(!led_test_esc_on() && !led_test_caps_on());
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));

    power_save_exit_soft_lock(&ctx, &cfg, &ops, false);
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && ctx.override == TRANSPORT_FORCE_BLE && wk_pin_is_high());

    gpio_test_set_pin(PIN_VBUS_DET, false);
    memset(&in, 0, sizeof(in));
    in.now_ms = 1000UL;
    in.vbus_present = false;
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && !ctx.usb_started && clock_sysclk_mhz() == 16UL);
    assert(uart_ble_test_get_pclk() == 16000000UL && !vial_hid_is_unlocked_at(1000UL));
    led_update(false, false, true, nv.led_flags, 1010UL);
    assert(led_test_caps_on());

    s_integ_wake_seq[0] = WAKE_SRC_KEY;
    s_integ_wake_seq[1] = WAKE_SRC_RTC;
    s_integ_wake_seq[2] = WAKE_SRC_KEY;
    s_integ_wake_idx = 0U;
    s_integ_wake_len = 3U;
    in.now_ms = 1200UL;
    clock_test_set_millis(in.now_ms);
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(!led_test_esc_on() && !led_test_caps_on());
    in.now_ms = 1300UL;
    clock_test_set_millis(in.now_ms);
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && out.enter_ble_reconnecting && ble_bridge_is_reconnecting(&s_integ_ble));
    led_update(false, false, true, nv.led_flags, 1305UL);
    assert(led_test_caps_on());
    data[0] = 0x04U;
    ble_bridge_queue_push_report(&s_integ_ble, 0U, data, 0U, 0U);
    data[0] = 0U;
    ble_bridge_queue_push_report(&s_integ_ble, 0U, data, 0U, 0U);
    assert(ble_bridge_queue_len(&s_integ_ble) == 2U);
    {
        uint8_t hint[4] = { 0xFDU, 0x02U, 0x01U, 0xFFU };
        ble_rx_event_t rxev;
        uart_ble_test_inject_rx(hint, 4U);
        assert(ble_bridge_poll_rx(&s_integ_ble, &rxev) && rxev.ble_status_hint);
        assert(ble_bridge_queue_pump(&s_integ_ble, 1310UL, true));
        assert(!ble_bridge_queue_pump(&s_integ_ble, 1310UL + BLE_RECONNECT_PACE_MS, true));
    }

    gpio_test_set_pin(PIN_VBUS_DET, true);
    in.vbus_present = true;
    in.now_ms = 1400UL;
    clock_test_set_millis(in.now_ms);
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && ctx.usb_started && clock_sysclk_mhz() == 48UL && uart_ble_test_get_pclk() == 48000000UL);
    {
        uint32_t fb_before = s_integ_flush_ble;
        power_save_toggle_manual(&ctx, &cfg, &ops);
        assert(ctx.state == PWR_STATE_USB_ACTIVE && !wk_pin_is_high() && s_integ_flush_ble == (fb_before + 1UL));
    }

    led_update(true, false, true, nv.led_flags, 1450UL);
    assert(led_test_esc_on() && led_test_caps_on());
    adc_batt_record_usb_charge(&s_integ_batt, 5000UL);
    rtc_lpm_test_set_elapsed_ms(12000UL);
    in.usb_suspended = true;
    in.usb_remote_wakeup_en = true;
    in.now_ms = 1500UL;
    clock_test_set_millis(in.now_ms);
    rtc_lpm_test_set_wake_result(WAKE_SRC_NONE);
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && clock_sysclk_mhz() == 16UL);
    assert(!s_integ_usb_clock_ble_clears_otg && s_integ_usb_clock_off_calls > 0UL && ctx.usb_started);
    assert(!led_test_esc_on() && !led_test_caps_on());
    assert(out.usb_charge_stop_ms == 12000UL);
    adc_batt_record_usb_charge(&s_integ_batt, out.usb_charge_stop_ms);
    assert(s_integ_batt.usb_charge_ms == 17000UL);
    in.now_ms = 1510UL;
    clock_test_set_millis(in.now_ms);
    rtc_lpm_test_set_elapsed_ms(0UL);
    rtc_lpm_test_set_wake_result(WAKE_SRC_KEY);
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(ctx.remote_wake_pending && ctx.state == PWR_STATE_USB_ACTIVE && clock_sysclk_mhz() == 48UL);
    assert(s_integ_usb_wake_calls == 1UL);
    led_update(true, false, true, nv.led_flags, 1515UL);
    assert(led_test_esc_on() && led_test_caps_on());

    in.usb_suspended = false;
    in.now_ms = 1520UL;
    clock_test_set_millis(in.now_ms);
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    power_save_set_override(&ctx, &cfg, TRANSPORT_FORCE_BLE, &ops);
    in.usb_suspended = true;
    in.now_ms = 1540UL;
    clock_test_set_millis(in.now_ms);
    rtc_lpm_test_set_wake_result(WAKE_SRC_KEY);
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_BLE_ACTIVE && s_integ_usb_wake_calls == 1UL && wk_pin_is_high());

    {
        uint64_t used_before_s7b = s_integ_batt.used_uams;
        rtc_lpm_test_set_elapsed_ms(8000UL);
        rtc_lpm_test_set_wake_result(WAKE_SRC_NONE);
        in.now_ms = 1600UL;
        clock_test_set_millis(in.now_ms);
        (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
        assert(!led_test_esc_on() && !led_test_caps_on());
        assert(out.usb_charge_stop_ms == 8000UL && s_integ_batt.used_uams == used_before_s7b);
    }
    adc_batt_record_usb_charge(&s_integ_batt, out.usb_charge_stop_ms);
    assert(s_integ_batt.usb_charge_ms == 25000UL);

    adc_batt_record_usb_charge(&s_integ_batt, 0UL);
    assert(s_integ_batt.usb_charge_ms == 0UL);

    rtc_lpm_set_usb_wkup_exti(true);
    assert(rtc_lpm_test_usb_wkup_exti_enabled());
    rtc_lpm_set_usb_wkup_exti(false);
    assert(!rtc_lpm_test_usb_wkup_exti_enabled());

    clock_test_set_usb_fail(true);
    gpio_test_set_pin(PIN_VBUS_DET, true);
    power_save_init(&ctx, &cfg, true, 2000UL, &ops);
    assert(!ctx.usb_started && ctx.state == PWR_STATE_BLE_ACTIVE && wk_pin_is_high());
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    clock_test_set_usb_fail(false);

    power_save_init(&ctx, &cfg, true, 3000UL, &ops);
    assert(ctx.usb_started && ctx.state == PWR_STATE_USB_ACTIVE && ctx.active_is_usb);
    memset(&in, 0, sizeof(in));
    in.vbus_present = true;
    in.usb_suspended = true;
    in.non_matrix_keep_awake = true;
    in.forward_progress = true;
    in.now_ms = 3010UL;
    clock_test_set_millis(in.now_ms);
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && !ctx.usb_clock_48m);
    clock_test_set_usb_fail(true);
    in.usb_suspended = false;
    in.now_ms = 3020UL;
    clock_test_set_millis(in.now_ms);
    (void)power_save_tick(&ctx, &cfg, &in, &ops, &out);
    assert(ctx.usb_started && !ctx.usb_clock_48m && !ctx.active_is_usb && ctx.state == PWR_STATE_BLE_ACTIVE);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    clock_test_set_usb_fail(false);
}

static void test_audit_round3_regressions(void) {
    mtkb60ble_nv_config_t cfg;
    keymap_state_t kst;
    keymap_output_t kout;
    uint16_t mat[MATRIX_ROWS] = { 0 };
    const power_save_ops_t ops = s_ps_test_ops;
    power_save_cfg_t pcfg = { 50U, 0U, 300U, 20U, false };
    power_save_ctx_t ctx;
    power_save_inputs_t in;
    power_save_tick_out_t out;
    ble_bridge_state_t st;
    uint8_t roll[6] = { 0x01U, 0x01U, 0x01U, 0x01U, 0x01U, 0x01U };
    uint8_t tx[64];
    uint8_t i;

    assert(clock_deadline_due(false, 0UL, 0x80000001UL));
    assert(clock_deadline_due(false, 0x12345678UL, 0UL));
    assert(clock_deadline_due(true, 0xFFFFFF00UL, 0x00000100UL));
    assert(!clock_deadline_due(true, 0x00000100UL, 0xFFFFFF00UL));
    assert(clock_deadline_due(true, 0x80000000UL, 0x80000000UL));

    init_test_cfg(&cfg);
    cfg.keymap[0][1][0] = 0x01E1U;
    cfg.keymap[0][1][1] = 0x02A9U;
    keymap_state_init(&kst);
    mat[1] = (1U << 0U);
    keymap_process_matrix(&cfg, mat, 10UL, &kst, &kout);
    assert(kout.mods == 0x03U && kout.keys[0] == 0U);
    mat[1] = 0U;
    keymap_process_matrix(&cfg, mat, 20UL, &kst, &kout);
    assert(kout.mods == 0U);
    mat[1] = (1U << 1U);
    keymap_process_matrix(&cfg, mat, 30UL, &kst, &kout);
    assert(kout.mods == 0x02U && kout.consumer_usage == 0x00E9U && kout.keys[0] == 0U);
    mat[1] = 0U;
    keymap_process_matrix(&cfg, mat, 40UL, &kst, &kout);
    assert(kout.mods == 0U && kout.consumer_usage == 0U);

    uart_ble_init(16000000UL);
    (void)uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx));
    assert(ble_bridge_send_keyboard(0x02U, roll));
    assert(uart_ble_test_take_tx(tx, (uint16_t)sizeof(tx)) == 12U && tx[0] == 0xFFU);
    for (i = 0U; i < 6U; ++i) {
        assert(tx[5U + i] == 0x01U);
    }
    ble_bridge_init(&st);
    ble_bridge_reconnect_begin(&st, 1000UL, (uint16_t)BLE_RECONNECT_T_RECONNECT_MS);
    ble_bridge_queue_push_report(&st, 0U, roll, 0U, 0U);
    assert(ble_bridge_queue_len(&st) == 1U && st.shadow_keys[0] == 0x01U && st.shadow_keys[1] == 0U);

    s_ps_mock_vbus_debounced = true;
    s_ps_mock_elapsed_idx = 0U;
    s_ps_mock_elapsed_len = 0U;
    power_save_init(&ctx, &pcfg, true, 0UL, &ops);
    power_save_toggle_manual(&ctx, &pcfg, &ops);
    memset(&in, 0, sizeof(in));
    in.vbus_present = true;
    in.usb_suspended = true;
    in.any_key_held = true;
    in.now_ms = 10UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    power_save_set_override(&ctx, &pcfg, TRANSPORT_AUTO, &ops);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && !s_ps_mock_usb_clk);
    in.any_key_held = false;
    in.non_matrix_keep_awake = true;
    in.forward_progress = true;
    in.now_ms = 100UL;
    s_ps_mock_vbus_debounced = false;
    in.usb_resume_signal = true;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && !s_ps_mock_usb_clk);
    s_ps_mock_vbus_debounced = true;
    in.now_ms = 110UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_clock_48m && s_ps_mock_usb_clk && ctx.remote_wake_pending);
    in.usb_resume_signal = false;
    in.now_ms = 200UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && !ctx.usb_clock_48m && !s_ps_mock_usb_clk);
    rtc_lpm_test_set_usb_wkup(true);
    assert(rtc_lpm_take_usb_wkup() && !rtc_lpm_take_usb_wkup());

    in.non_matrix_keep_awake = false;
    in.forward_progress = false;
    in.usb_remote_wakeup_en = true;
    s_ps_mock_wake_seq[0] = WAKE_SRC_USB;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 300UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_clock_48m && ctx.remote_wake_pending);
    in.now_ms = 349UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_clock_48m);
    in.now_ms = 350UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED && !ctx.usb_clock_48m && !s_ps_mock_usb_clk && !ctx.remote_wake_pending);
    in.any_key_held = true;
    in.now_ms = 400UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(out.trigger_remote_wakeup && ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_clock_48m);

    {
        in.any_key_held = false;
        in.usb_remote_wakeup_en = false;
        in.now_ms = 500UL;
        (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
        assert(ctx.state == PWR_STATE_USB_SUSPENDED && !ctx.usb_clock_48m);
        s_ps_mock_wake_seq[0] = WAKE_SRC_USB;
        s_ps_mock_wake_idx = 0U;
        s_ps_mock_wake_len = 1U;
        in.now_ms = 600UL;
        (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
        assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.remote_wake_pending);
        tud_suspend_cb(false);
        usb_hid_test_bus_reset();
        in.usb_suspended = usb_desc_is_suspended();
        assert(!in.usb_suspended);
        for (in.now_ms = 610UL; in.now_ms <= 900UL; in.now_ms += 10UL) {
            (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
            assert(ctx.state == PWR_STATE_USB_ACTIVE && ctx.usb_clock_48m && s_ps_mock_usb_clk);
            assert(!ctx.remote_wake_pending);
        }
        tud_mount_cb();
        assert(!usb_desc_is_suspended());

        usb_hid_test_set_mounted(false);
        tud_suspend_cb(false);
        in.usb_suspended = usb_desc_is_suspended();
        assert(in.usb_suspended);
        in.now_ms = 1000UL;
        (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
        assert(ctx.state == PWR_STATE_USB_SUSPENDED && !ctx.usb_clock_48m);
        tud_mount_cb();
    }
}

static void sim_transport_switch_reset(keymap_state_t *st, const mtkb60ble_nv_config_t *cfg, const uint16_t held[MATRIX_ROWS]) {
    keymap_state_reset_keys(st);
    keymap_state_swallow_held(st, cfg, held);
}

static void test_mode_key_swallow_regressions(void) {
    mtkb60ble_nv_config_t cfg;
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS];
    uint32_t t = 10UL;
    uint16_t i;
    uint8_t n;
    uint8_t order;

    init_test_cfg(&cfg);
    cfg.keymap[0][0][8] = KC_USER_MODE_TOG;
    keymap_state_init(&st);
    memset(mat, 0, sizeof(mat));
    mat[0] = (uint16_t)(1U << 8U);
    keymap_process_matrix(&cfg, mat, t, &st, &out);
    assert(out.action_event == KC_USER_MODE_TOG);
    n = 1U;
    sim_transport_switch_reset(&st, &cfg, mat);
    for (i = 0U; i < 200U; ++i) {
        t += 5UL;
        keymap_process_matrix(&cfg, mat, t, &st, &out);
        if (out.action_event == KC_USER_MODE_TOG) {
            n++;
        }
    }
    assert(n == 1U);
    mat[0] = 0U;
    t += 5UL;
    keymap_process_matrix(&cfg, mat, t, &st, &out);
    assert(out.action_event == 0U);
    mat[0] = (uint16_t)(1U << 8U);
    t += 5UL;
    keymap_process_matrix(&cfg, mat, t, &st, &out);
    assert(out.action_event == KC_USER_MODE_TOG);

    for (order = 0U; order < 2U; ++order) {
        init_test_cfg(&cfg);
        cfg.keymap[0][0][0] = KC_ESC;
        cfg.keymap[0][0][4] = QK_MO(1U);
        cfg.keymap[0][0][8] = 0x05U;
        cfg.keymap[1][0][8] = KC_USER_MODE_TOG;
        keymap_state_init(&st);
        t += 10UL;
        memset(mat, 0, sizeof(mat));
        mat[0] = (uint16_t)(1U << 4U);
        keymap_process_matrix(&cfg, mat, t, &st, &out);
        assert(out.keys[0] == 0U && out.action_event == 0U);
        mat[0] = (uint16_t)((1U << 4U) | (1U << 8U));
        t += 5UL;
        keymap_process_matrix(&cfg, mat, t, &st, &out);
        assert(out.action_event == KC_USER_MODE_TOG);
        sim_transport_switch_reset(&st, &cfg, mat);
        for (i = 0U; i < 50U; ++i) {
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            assert(out.action_event == 0U && out.keys[0] == 0U && out.mods == 0U && out.consumer_usage == 0U);
        }
        if (order == 0U) {
            mat[0] = (uint16_t)(1U << 8U);
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            assert(out.action_event == 0U && out.keys[0] == 0U && out.mods == 0U);
            mat[0] = 0U;
        } else {
            mat[0] = (uint16_t)(1U << 4U);
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            assert(out.action_event == 0U && out.keys[0] == 0U && out.mods == 0U);
            mat[0] = 0U;
        }
        for (i = 0U; i < 10U; ++i) {
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            assert(out.action_event == 0U && out.keys[0] == 0U && out.mods == 0U && out.consumer_usage == 0U);
        }
        mat[0] = (uint16_t)(1U << 1U);
        t += 5UL;
        keymap_process_matrix(&cfg, mat, t, &st, &out);
        assert(out.keys[0] == KC_A);
        mat[0] = 0U;
        t += 5UL;
        keymap_process_matrix(&cfg, mat, t, &st, &out);
        assert(out.keys[0] == 0U);
        mat[0] = (uint16_t)((1U << 4U) | (1U << 8U));
        t += 5UL;
        keymap_process_matrix(&cfg, mat, t, &st, &out);
        assert(out.action_event == KC_USER_MODE_TOG);
        mat[0] = 0U;
        t += 5UL;
        keymap_process_matrix(&cfg, mat, t, &st, &out);
        assert(out.action_event == 0U && out.keys[0] == 0U);
    }

    init_test_cfg(&cfg);
    cfg.keymap[0][0][8] = KC_USER_MODE_TOG;
    keymap_state_init(&st);
    memset(mat, 0, sizeof(mat));
    mat[0] = (uint16_t)(1U << 8U);
    keymap_process_matrix(&cfg, mat, 1000UL, &st, &out);
    assert(out.action_event == KC_USER_MODE_TOG);
    sim_transport_switch_reset(&st, &cfg, mat);
    mat[0] = (uint16_t)((1U << 8U) | (1U << 1U));
    keymap_process_matrix(&cfg, mat, 1005UL, &st, &out);
    assert(out.action_event == 0U && out.keys[0] == KC_A);
    mat[0] = (uint16_t)(1U << 8U);
    keymap_process_matrix(&cfg, mat, 1010UL, &st, &out);
    assert(out.action_event == 0U && out.keys[0] == 0U);
    mat[0] = (uint16_t)((1U << 8U) | (1U << 1U));
    keymap_process_matrix(&cfg, mat, 1015UL, &st, &out);
    assert(out.keys[0] == KC_A);
    mat[0] = 0U;
    keymap_process_matrix(&cfg, mat, 1020UL, &st, &out);
    assert(out.action_event == 0U && out.keys[0] == 0U);

    init_test_cfg(&cfg);
    keymap_state_init(&st);
    memset(mat, 0, sizeof(mat));
    mat[0] = (uint16_t)(1U << 1U);
    keymap_process_matrix(&cfg, mat, 2000UL, &st, &out);
    assert(out.keys[0] == KC_A);
    keymap_state_reset_keys(&st);
    keymap_process_matrix(&cfg, mat, 2005UL, &st, &out);
    assert(out.keys[0] == KC_A);
    keymap_state_swallow_held(&st, &cfg, mat);
    keymap_state_init(&st);
    keymap_process_matrix(&cfg, mat, 2010UL, &st, &out);
    assert(out.keys[0] == KC_A);
}

static void test_aud140_layer_hold_regressions(void) {
    mtkb60ble_nv_config_t cfg;
    keymap_state_t st;
    keymap_output_t out;
    uint16_t mat[MATRIX_ROWS];
    uint16_t seen[2];
    uint32_t t = 3000UL;
    uint8_t path;
    uint8_t act;
    uint8_t n;
    uint8_t i;

    for (path = 0U; path < 2U; ++path) {
        for (act = 0U; act < 2U; ++act) {
            uint16_t first = (act == 0U) ? KC_USER_BT_CH1 : KC_USER_MODE_TOG;

            init_test_cfg(&cfg);
            cfg.keymap[0][0][4] = QK_MO(1U);
            cfg.keymap[0][0][9] = KC_A;
            cfg.keymap[1][0][8] = first;
            cfg.keymap[1][0][9] = KC_USER_BT_CH2;
            keymap_state_init(&st);
            n = 0U;
            memset(mat, 0, sizeof(mat));

            mat[0] = (uint16_t)(1U << 4U);
            t += 10UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            assert(out.action_event == 0U && out.keys[0] == 0U);

            mat[0] = (uint16_t)((1U << 4U) | (1U << 8U));
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            if (out.action_event != 0U) {
                seen[n++] = out.action_event;
            }
            assert(out.keys[0] == 0U);
            if (path == 0U) {
                sim_transport_switch_reset(&st, &cfg, mat);
            }
            for (i = 0U; i < 50U; ++i) {
                t += 5UL;
                keymap_process_matrix(&cfg, mat, t, &st, &out);
                assert(out.action_event == 0U && out.keys[0] == 0U && out.mods == 0U);
            }

            mat[0] = (uint16_t)(1U << 4U);
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            assert(out.action_event == 0U && out.keys[0] == 0U);

            mat[0] = (uint16_t)((1U << 4U) | (1U << 9U));
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            if (out.action_event != 0U) {
                seen[n++] = out.action_event;
            }
            assert(out.keys[0] == 0U);

            mat[0] = (uint16_t)(1U << 4U);
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            assert(out.keys[0] == 0U && out.action_event == 0U);

            mat[0] = 0U;
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &out);
            assert(out.keys[0] == 0U && out.action_event == 0U);

            assert(n == 2U && seen[0] == first && seen[1] == KC_USER_BT_CH2);
        }
    }
}

static void test_aud150_soft_lock_output_gate(void) {
    const power_save_ops_t ops = s_ps_test_ops;
    power_save_cfg_t pcfg = { 50U, 0U, 300U, 20U, false };
    power_save_ctx_t ctx;
    power_save_inputs_t in;
    power_save_tick_out_t tout;
    uint32_t t;

    power_save_init(&ctx, &pcfg, true, 0UL, &ops);
    assert(!power_save_output_blocked(&ctx) && !power_save_action_blocked(&ctx));
    power_save_enter_soft_lock(&ctx, &ops);
    assert(ctx.state == PWR_STATE_SOFT_LOCK);
    assert(power_save_output_blocked(&ctx) && power_save_action_blocked(&ctx));

    power_save_init(&ctx, &pcfg, false, 0UL, &ops);
    power_save_enter_soft_lock(&ctx, &ops);
    assert(power_save_output_blocked(&ctx) && power_save_action_blocked(&ctx));
    memset(&in, 0, sizeof(in));
    in.now_ms = 40000UL;
    in.any_key_held = true;
    in.unlock_combo_now = true;
    for (t = 40000UL; t < 43000UL; t += 5UL) {
        in.now_ms = t;
        (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
        assert(ctx.state == PWR_STATE_SOFT_LOCK);
        assert(power_save_output_blocked(&ctx) && power_save_action_blocked(&ctx));
    }
    in.now_ms = 43005UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    assert(ctx.state != PWR_STATE_SOFT_LOCK && !power_save_action_blocked(&ctx));
    assert(power_save_output_blocked(&ctx));
    in.any_key_held = false;
    in.unlock_combo_now = false;
    in.now_ms = 43010UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    assert(!ctx.soft_lock_swallow_until_release && !power_save_output_blocked(&ctx));
}

static bool aud_key_event(const keymap_output_t *o, uint16_t kc) {
    if (kc == KC_USER_MAC_DND) {
        return o->system_usage == 0x009BU;
    }
    return o->action_event == kc;
}

static void test_aud141_146_regressions(void) {
    static const uint16_t action_kcs[] = {
        KC_USER_BT_CH1, KC_USER_BT_CH2, KC_USER_BT_CH3, KC_USER_BT_PAIR, KC_USER_BT_UNPAIR,
        KC_USER_RF_24G, KC_USER_MODE_TOG, KC_USER_SOFT_LOCK, KC_USER_BATT_Q, KC_USER_NKRO_TOG,
        KC_USER_HOST_TOG, QK_BOOT, KC_USER_MAC_DND
    };
    mtkb60ble_nv_config_t cfg;
    keymap_state_t st;
    keymap_output_t kout;
    keymap_boot_hold_t bh;
    power_save_ctx_t ctx;
    uint16_t mat[MATRIX_ROWS];
    uint32_t t;
    uint8_t k;
    uint8_t mode;
    uint8_t edges;
    bool prev;

    init_test_cfg(&cfg);
    cfg.keymap[0][0][8] = KC_USER_MAC_DND;
    keymap_state_init(&st);
    memset(mat, 0, sizeof(mat));
    mat[0] = (uint16_t)(1U << 8U);
    keymap_process_matrix(&cfg, mat, 10UL, &st, &kout);
    assert(kout.system_usage == 0x009BU && kout.consumer_usage == 0U);
    keymap_process_matrix(&cfg, mat, 20UL, &st, &kout);
    assert(kout.system_usage == 0x009BU);
    memset(mat, 0, sizeof(mat));
    keymap_process_matrix(&cfg, mat, 30UL, &st, &kout);
    assert(kout.system_usage == 0U && kout.consumer_usage == 0U);
    cfg.keymap[0][0][8] = KC_USER_MAC_MCTL;
    mat[0] = (uint16_t)(1U << 8U);
    keymap_process_matrix(&cfg, mat, 40UL, &st, &kout);
    assert(kout.consumer_usage == 0x029FU && kout.system_usage == 0U);

    for (k = 0U; k < (uint8_t)(sizeof(action_kcs) / sizeof(action_kcs[0])); ++k) {
        for (mode = 0U; mode < 2U; ++mode) {
            uint16_t kc = action_kcs[k];

            init_test_cfg(&cfg);
            cfg.keymap[0][0][8] = kc;
            keymap_state_init(&st);
            memset(mat, 0, sizeof(mat));
            t = 100UL;
            edges = 0U;
            prev = false;
            mat[0] = (uint16_t)(1U << 8U);
            keymap_process_matrix(&cfg, mat, t, &st, &kout);
            prev = aud_key_event(&kout, kc);
            edges = prev ? 1U : 0U;
            if (mode == 0U) {
                sim_transport_switch_reset(&st, &cfg, mat);
            }
            for (t = 105UL; t < 1105UL; t += 5UL) {
                bool now_ev;
                keymap_process_matrix(&cfg, mat, t, &st, &kout);
                now_ev = aud_key_event(&kout, kc);
                if (now_ev && !prev) {
                    edges++;
                }
                prev = now_ev;
            }
            assert(edges == 1U);
            memset(mat, 0, sizeof(mat));
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &kout);
            assert(!aud_key_event(&kout, kc));
            mat[0] = (uint16_t)(1U << 8U);
            t += 5UL;
            keymap_process_matrix(&cfg, mat, t, &st, &kout);
            assert(aud_key_event(&kout, kc));
            edges++;
            assert(edges == 2U);
        }
    }

    memset(&ctx, 0, sizeof(ctx));
    ctx.usb_vbus_present = true;
    ctx.state = PWR_STATE_USB_ACTIVE;
    ctx.override = TRANSPORT_AUTO;
    assert(power_save_channel_key_needs_ble(&ctx));
    ctx.override = TRANSPORT_FORCE_BLE;
    assert(!power_save_channel_key_needs_ble(&ctx));
    ctx.override = TRANSPORT_AUTO;
    ctx.usb_vbus_present = false;
    assert(!power_save_channel_key_needs_ble(&ctx));
    ctx.usb_vbus_present = true;
    ctx.state = PWR_STATE_SOFT_LOCK;
    assert(!power_save_channel_key_needs_ble(&ctx));

    memset(&bh, 0, sizeof(bh));
    assert(!keymap_boot_hold_step(&bh, true, true, 1000UL));
    for (t = 1001UL; t < 4000UL; t += 7UL) {
        assert(!keymap_boot_hold_step(&bh, false, true, t));
    }
    assert(keymap_boot_hold_step(&bh, false, true, 4000UL));
    assert(!keymap_boot_hold_step(&bh, false, true, 4001UL));
    assert(!keymap_boot_hold_step(&bh, false, false, 4002UL));
    assert(!keymap_boot_hold_armed(&bh));
    assert(!keymap_boot_hold_step(&bh, true, true, 7000UL));
    assert(keymap_boot_hold_armed(&bh));
    assert(!keymap_boot_hold_step(&bh, false, false, 7100UL));
    assert(!keymap_boot_hold_step(&bh, true, true, 7200UL));
    assert(keymap_boot_hold_armed(&bh));
    keymap_boot_hold_cancel(&bh);
    memset(&bh, 0, sizeof(bh));
    assert(!keymap_boot_hold_step(&bh, true, true, 0UL));
    assert(keymap_boot_hold_armed(&bh));
    assert(!keymap_boot_hold_step(&bh, true, true, 2999UL));
    assert(keymap_boot_hold_step(&bh, false, true, 3000UL));
    assert(!keymap_boot_hold_step(&bh, false, true, 3001UL));
    memset(&bh, 0, sizeof(bh));
    assert(!keymap_boot_hold_step(&bh, true, true, 100UL));
    assert(!keymap_boot_hold_step(&bh, true, false, 1000UL));
    assert(!keymap_boot_hold_armed(&bh));
    assert(!keymap_boot_hold_step(&bh, true, true, 1100UL));
    assert(keymap_boot_hold_armed(&bh));

    init_test_cfg(&cfg);
    memset(mat, 0, sizeof(mat));
    assert(!keymap_kc_physically_held(&cfg, mat, QK_BOOT));
    mat[0] = (uint16_t)(1U << 9U);
    assert(keymap_kc_physically_held(&cfg, mat, QK_BOOT));
    mat[0] = (uint16_t)(1U << 8U);
    assert(!keymap_kc_physically_held(&cfg, mat, QK_BOOT));
}

static void test_aud146_soft_lock_hold(void) {
    const power_save_ops_t ops = s_ps_test_ops;
    power_save_cfg_t pcfg = { 50U, 0U, 300U, 20U, false };
    power_save_ctx_t c;
    power_save_ctx_t ctx;
    power_save_inputs_t in;
    power_save_tick_out_t tout;
    uint32_t t;

    memset(&c, 0, sizeof(c));
    power_save_unlock_hold_start(&c, 0UL);
    for (t = 5UL; t < 3000UL; t += 5UL) {
        assert(power_save_unlock_hold_step(&c, true, t) == POWER_SAVE_HOLD_WAIT);
    }
    assert(power_save_unlock_hold_step(&c, true, 3000UL) == POWER_SAVE_HOLD_UNLOCK);
    assert(!c.unlock_hold_active);

    memset(&c, 0, sizeof(c));
    power_save_unlock_hold_start(&c, 0UL);
    for (t = 5UL; t <= 2900UL; t += 5UL) {
        assert(power_save_unlock_hold_step(&c, true, t) == POWER_SAVE_HOLD_WAIT);
    }
    assert(power_save_unlock_hold_step(&c, false, 2905UL) == POWER_SAVE_HOLD_WAIT);
    assert(power_save_unlock_hold_step(&c, false, 2930UL) == POWER_SAVE_HOLD_GIVE_UP);
    assert(power_save_unlock_hold_step(&c, true, 2935UL) == POWER_SAVE_HOLD_IDLE);

    memset(&c, 0, sizeof(c));
    power_save_unlock_hold_start(&c, 0UL);
    for (t = 5UL; t <= 1000UL; t += 5UL) {
        assert(power_save_unlock_hold_step(&c, true, t) == POWER_SAVE_HOLD_WAIT);
    }
    assert(power_save_unlock_hold_step(&c, false, 1005UL) == POWER_SAVE_HOLD_WAIT);
    assert(power_save_unlock_hold_step(&c, true, 1010UL) == POWER_SAVE_HOLD_WAIT);
    for (t = 1015UL; t < 3000UL; t += 5UL) {
        assert(power_save_unlock_hold_step(&c, true, t) == POWER_SAVE_HOLD_WAIT);
    }
    assert(power_save_unlock_hold_step(&c, true, 3000UL) == POWER_SAVE_HOLD_UNLOCK);

    memset(&c, 0, sizeof(c));
    power_save_unlock_hold_start(&c, 0UL);
    for (t = 5UL; t <= 1000UL; t += 5UL) {
        assert(power_save_unlock_hold_step(&c, true, t) == POWER_SAVE_HOLD_WAIT);
    }
    assert(power_save_unlock_hold_step(&c, false, 1100UL) == POWER_SAVE_HOLD_GIVE_UP);
    power_save_unlock_hold_start(&c, 1200UL);
    for (t = 1205UL; t < 4200UL; t += 5UL) {
        assert(power_save_unlock_hold_step(&c, true, t) == POWER_SAVE_HOLD_WAIT);
    }
    assert(power_save_unlock_hold_step(&c, true, 4200UL) == POWER_SAVE_HOLD_UNLOCK);

    memset(&c, 0, sizeof(c));
    power_save_unlock_hold_start(&c, 100UL);
    assert(power_save_unlock_hold_step(&c, true, 50UL) == POWER_SAVE_HOLD_WAIT);
    assert(power_save_unlock_hold_step(&c, false, 60UL) == POWER_SAVE_HOLD_WAIT);
    assert(power_save_unlock_hold_step(&c, false, 121UL) == POWER_SAVE_HOLD_GIVE_UP);

    power_save_init(&ctx, &pcfg, true, 0UL, &ops);
    power_save_enter_soft_lock(&ctx, &ops);
    assert(ctx.state == PWR_STATE_SOFT_LOCK);
    memset(&in, 0, sizeof(in));
    in.vbus_present = true;
    for (t = 1000UL; t < 4000UL; t += 5UL) {
        in.now_ms = t;
        in.unlock_combo_now = true;
        (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
        assert(ctx.state == PWR_STATE_SOFT_LOCK);
    }
    in.now_ms = 4000UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    assert(ctx.state != PWR_STATE_SOFT_LOCK);

    power_save_init(&ctx, &pcfg, false, 0UL, &ops);
    power_save_enter_soft_lock(&ctx, &ops);
    s_ps_mock_unlock = true;
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    memset(&in, 0, sizeof(in));
    in.now_ms = 10000UL;
    in.unlock_combo_now = true;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    assert(ctx.state == PWR_STATE_SOFT_LOCK && ctx.unlock_window_active && !ctx.unlock_hold_active);
    for (t = 10005UL; t < 12990UL; t += 5UL) {
        in.now_ms = t;
        (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
        assert(ctx.state == PWR_STATE_SOFT_LOCK);
    }
    in.now_ms = 13080UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    assert(ctx.state != PWR_STATE_SOFT_LOCK);

    power_save_init(&ctx, &pcfg, false, 0UL, &ops);
    power_save_enter_soft_lock(&ctx, &ops);
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    in.now_ms = 20000UL;
    in.unlock_combo_now = true;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    assert(ctx.unlock_window_active && !ctx.unlock_hold_active);
    in.now_ms = 20005UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    assert(ctx.unlock_hold_active);
    s_ps_mock_wake_len = 0U;
    for (t = 20010UL; t <= 20010UL; t += 5UL) {
        in.now_ms = t;
        (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    }
    in.unlock_combo_now = false;
    in.now_ms = 20015UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    assert(ctx.state == PWR_STATE_SOFT_LOCK && ctx.unlock_hold_active);
    s_ps_mock_unlock = false;
    s_ps_mock_wake_len = 0U;
    in.now_ms = 20050UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
    assert(ctx.state == PWR_STATE_SOFT_LOCK && !ctx.unlock_hold_active);
    assert(ctx.spurious_wake_count >= 1UL);
}

static void test_aud146_real_debounce_unlock(void) {
    const power_save_ops_t ops = s_ps_test_ops;
    power_save_cfg_t pcfg = { 50U, 0U, 300U, 20U, false };
    static const uint8_t wins[2] = { 5U, 20U };
    uint8_t e;
    uint8_t w;
    uint8_t early;

    for (e = 0U; e < 2U; ++e) {
        for (w = 0U; w < 2U; ++w) {
            for (early = 0U; early < 2U; ++early) {
                const uint32_t t0 = 10000UL;
                uint16_t raw[MATRIX_ROWS];
                matrix_debounce_t db;
                power_save_ctx_t ctx;
                power_save_inputs_t in;
                power_save_tick_out_t tout;
                uint32_t t;
                bool eager = (e != 0U);

                memset(raw, 0, sizeof(raw));
                raw[4] = (uint16_t)(1U << 7U);
                raw[1] = (uint16_t)(1U << 7U);
                matrix_debounce_init(&db);
                power_save_init(&ctx, &pcfg, false, 0UL, &ops);
                power_save_enter_soft_lock(&ctx, &ops);
                memset(&in, 0, sizeof(in));
                s_ps_mock_unlock = true;
                s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
                s_ps_mock_wake_idx = 0U;
                s_ps_mock_wake_len = 1U;
                in.now_ms = t0;
                (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
                s_ps_mock_wake_len = 0U;
                assert(ctx.unlock_window_active && !ctx.unlock_hold_active);

                for (t = t0 + 1UL; t < t0 + 3500UL; ++t) {
                    if (early != 0U && t >= t0 + 1000UL) {
                        memset(raw, 0, sizeof(raw));
                        s_ps_mock_unlock = false;
                    }
                    (void)matrix_debounce_step(raw, t, wins[w], eager, &db);
                    in.now_ms = t;
                    in.unlock_combo_now = keymap_check_unlock_combo(db.debounced);
                    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &tout);
                    if (ctx.state != PWR_STATE_SOFT_LOCK) {
                        break;
                    }
                }
                if (early != 0U) {
                    assert(ctx.state == PWR_STATE_SOFT_LOCK && !ctx.unlock_hold_active);
                    assert(ctx.spurious_wake_count >= 1UL);
                } else {
                    assert(ctx.state != PWR_STATE_SOFT_LOCK);
                    assert(ctx.unlock_hold_start_ms <= t0 + 1UL + wins[w]);
                    assert(t == ctx.unlock_hold_start_ms + POWER_SAVE_UNLOCK_HOLD_MS);
                }
            }
        }
    }
}

typedef struct {
    uint8_t row;
    uint8_t col;
    uint32_t on_ms;
    uint32_t off_ms;
} aud157_key_t;

static aud157_key_t s_a157_keys[16];
static uint8_t s_a157_nkeys;
static bool s_a157_held;
static bool s_a157_combo;
static uint16_t s_a157_rtc_secs[16];
static uint8_t s_a157_rtc_n;

static void aud157_key(uint8_t row, uint8_t col, uint32_t on_ms, uint32_t off_ms) {
    s_a157_keys[s_a157_nkeys].row = row;
    s_a157_keys[s_a157_nkeys].col = col;
    s_a157_keys[s_a157_nkeys].on_ms = on_ms;
    s_a157_keys[s_a157_nkeys].off_ms = off_ms;
    s_a157_nkeys++;
}

static void aud157_sched(uint32_t t, uint16_t raw[MATRIX_ROWS]) {
    uint8_t i;

    for (i = 0U; i < s_a157_nkeys; ++i) {
        if (t >= s_a157_keys[i].on_ms && t < s_a157_keys[i].off_ms) {
            raw[s_a157_keys[i].row] |= (uint16_t)(1U << s_a157_keys[i].col);
        }
    }
}

static uint32_t aud157_stop_masked(bool arm_rtc, uint16_t sec, bool uart_wake, bool vbus_high, uint8_t rm, uint16_t cm) {
    (void)uart_wake;
    (void)vbus_high;
    (void)rm;
    (void)cm;
    if (arm_rtc) {
        if (s_a157_rtc_n < 16U) {
            s_a157_rtc_secs[s_a157_rtc_n++] = sec;
        }
        return WAKE_SRC_RTC;
    }
    return s_a157_held ? WAKE_SRC_KEY : WAKE_SRC_NONE;
}

static bool aud157_check_unlock(uint32_t debounce_ms) {
    (void)debounce_ms;
    return s_a157_combo;
}

static power_save_tick_out_t s_a157_out;

static bool aud157_step(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops,
    matrix_debounce_t *db,
    bool eager,
    uint32_t t
) {
    uint16_t raw[MATRIX_ROWS];
    power_save_inputs_t in;
    uint8_t r;

    memset(raw, 0, sizeof(raw));
    aud157_sched(t, raw);
    s_a157_held = false;
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        s_a157_held = s_a157_held || (raw[r] != 0U);
    }
    s_a157_combo = keymap_check_unlock_combo(raw);
    (void)matrix_debounce_step(raw, t, 5U, eager, db);
    memset(&in, 0, sizeof(in));
    in.now_ms = t;
    in.any_key_held = s_a157_held;
    in.unlock_combo_now = keymap_check_unlock_combo(db->debounced);
    in.crushed_unlock_row = keymap_unlock_wake_held(raw) && !in.unlock_combo_now;
    (void)power_save_tick(ctx, cfg, &in, ops, &s_a157_out);
    return ctx->state != PWR_STATE_SOFT_LOCK;
}

static uint32_t aud157_run(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops,
    matrix_debounce_t *db,
    bool eager,
    uint32_t t_from,
    uint32_t t_to
) {
    uint32_t t;

    for (t = t_from; t < t_to; t += 5UL) {
        if (aud157_step(ctx, cfg, ops, db, eager, t)) {
            return t;
        }
    }
    return 0UL;
}

static void aud157_begin(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops,
    matrix_debounce_t *db
) {
    power_save_init(ctx, cfg, false, 0UL, ops);
    power_save_enter_soft_lock(ctx, ops);
    matrix_debounce_init(db);
    s_a157_rtc_n = 0U;
    s_a157_nkeys = 0U;
}

static void aud157_expect_stuck_backoff(
    power_save_ctx_t *ctx,
    const power_save_cfg_t *cfg,
    const power_save_ops_t *ops,
    matrix_debounce_t *db,
    bool eager,
    uint32_t release_ms
) {
    uint32_t n;

    assert(aud157_run(ctx, cfg, ops, db, eager, 0UL, 1995UL) == 0UL);
    assert(s_a157_rtc_n == 0U);
    assert(aud157_run(ctx, cfg, ops, db, eager, 1995UL, 2005UL) == 0UL);
    assert(s_a157_rtc_n >= 1U);
    assert(aud157_run(ctx, cfg, ops, db, eager, 2005UL, release_ms - 5UL) == 0UL);
    assert(s_a157_rtc_n >= 5U);
    assert(s_a157_rtc_secs[0] == 2U && s_a157_rtc_secs[1] == 4U && s_a157_rtc_secs[2] == 8U);
    assert(s_a157_rtc_secs[3] == 16U && s_a157_rtc_secs[4] == 30U);
    assert(aud157_run(ctx, cfg, ops, db, eager, release_ms - 5UL, release_ms) == 0UL);
    n = s_a157_rtc_n;
    assert(aud157_run(ctx, cfg, ops, db, eager, release_ms, release_ms + 5UL) == 0UL);
    assert(ctx->soft_lock_consec_crushed == 0U && ctx->soft_lock_backoff_sec == 2U);
    assert(s_a157_rtc_n == n);
    assert(aud157_run(ctx, cfg, ops, db, eager, release_ms + 5UL, release_ms + 9000UL) == 0UL);
    assert(s_a157_rtc_n == n && ctx->state == PWR_STATE_SOFT_LOCK);
}

static void test_aud157_battery_unlock_window(void) {
    power_save_ops_t ops = s_ps_test_ops;
    power_save_cfg_t pcfg = { 50U, 0U, 300U, 20U, false };
    power_save_ctx_t ctx;
    matrix_debounce_t db;
    const uint32_t gaps[2] = { 30UL, 200UL };
    uint32_t ge;
    uint32_t g;
    uint32_t o;
    uint32_t t2;
    uint32_t ut;
    uint32_t i;

    ops.stop_masked = aud157_stop_masked;
    ops.check_unlock_combo = aud157_check_unlock;

    for (ge = 0UL; ge < 2UL; ++ge) {
        for (g = 0UL; g < 2UL; ++g) {
            for (o = 0UL; o < 2UL; ++o) {
                t2 = 1000UL + gaps[g];
                aud157_begin(&ctx, &pcfg, &ops, &db);
                if (o == 0UL) {
                    aud157_key(4U, 7U, 1000UL, t2 + 3500UL);
                    aud157_key(1U, 7U, t2, t2 + 3500UL);
                } else {
                    aud157_key(1U, 7U, 1000UL, t2 + 3500UL);
                    aud157_key(4U, 7U, t2, t2 + 3500UL);
                }
                ut = aud157_run(&ctx, &pcfg, &ops, &db, ge != 0UL, 0UL, t2 + 3500UL);
                assert(ut >= t2 + 3000UL && ut <= t2 + 3015UL);
                assert(ctx.spurious_wake_count == 0UL);
            }
        }
    }

    for (ge = 0UL; ge < 2UL; ++ge) {
        aud157_begin(&ctx, &pcfg, &ops, &db);
        for (i = 0UL; i < 5UL; ++i) {
            aud157_key(4U, 7U, 1000UL + i * 1500UL, 2000UL + i * 1500UL);
            aud157_key(1U, 7U, 1000UL + i * 1500UL, 2000UL + i * 1500UL);
        }
        aud157_key(4U, 7U, 8500UL, 12000UL);
        aud157_key(1U, 7U, 8500UL, 12000UL);
        ut = aud157_run(&ctx, &pcfg, &ops, &db, ge != 0UL, 0UL, 12000UL);
        assert(ut >= 11500UL && ut <= 11515UL);
        assert(ctx.soft_lock_consec_crushed <= 1U);
    }

    for (ge = 0UL; ge < 2UL; ++ge) {
        aud157_begin(&ctx, &pcfg, &ops, &db);
        aud157_key(4U, 7U, 1000UL, 61000UL);
        aud157_expect_stuck_backoff(&ctx, &pcfg, &ops, &db, ge != 0UL, 61000UL);
    }

    for (ge = 0UL; ge < 2UL; ++ge) {
        aud157_begin(&ctx, &pcfg, &ops, &db);
        aud157_key(4U, 7U, 1000UL, 2000UL);
        aud157_key(1U, 7U, 1000UL, 2000UL);
        assert(aud157_run(&ctx, &pcfg, &ops, &db, ge != 0UL, 0UL, 10000UL) == 0UL);
        assert(ctx.state == PWR_STATE_SOFT_LOCK && !ctx.unlock_hold_active);
    }
}

static void test_aud158_unlock_columns_and_wake_keys(void) {
    power_save_ops_t ops = s_ps_test_ops;
    ops.stop_masked = aud157_stop_masked;
    ops.check_unlock_combo = aud157_check_unlock;
    power_save_cfg_t pcfg = { 50U, 0U, 300U, 20U, false };
    power_save_ctx_t ctx;
    matrix_debounce_t db;
    mtkb60ble_nv_config_t def;
    uint16_t raw[MATRIX_ROWS];
    uint8_t rm = 0U;
    uint16_t cm = 0U;
    static const uint16_t cols[3] = { 3U, 7U, 8U };
    uint32_t i;
    uint32_t ut;

    memset(raw, 0, sizeof(raw));
    raw[1] = (uint16_t)(1U << 7U);
    for (i = 0UL; i < 3UL; ++i) {
        raw[4] = (uint16_t)(1U << cols[i]);
        assert(keymap_check_unlock_combo(raw));
    }
    raw[4] = (uint16_t)(1U << 6U);
    assert(!keymap_check_unlock_combo(raw));
    raw[4] = (uint16_t)(1U << 3U);
    raw[1] = 0U;
    assert(!keymap_check_unlock_combo(raw));

    keymap_get_unlock_wake_masks(&rm, &cm);
    assert(rm == 0x12U && cm == 0x0188U);

    memset(raw, 0, sizeof(raw));
    raw[1] = (uint16_t)(1U << 3U);
    assert(keymap_unlock_wake_held(raw));
    raw[1] = (uint16_t)(1U << 8U);
    assert(keymap_unlock_wake_held(raw));
    raw[1] = (uint16_t)(1U << 6U);
    assert(!keymap_unlock_wake_held(raw));
    raw[1] = 0U;
    raw[0] = (uint16_t)(1U << 3U);
    assert(!keymap_unlock_wake_held(raw));
    raw[0] = 0U;
    raw[4] = (uint16_t)(1U << 6U);
    assert(!keymap_unlock_wake_held(raw));
    raw[4] = (uint16_t)(1U << 8U);
    assert(keymap_unlock_wake_held(raw));

    flash_store_fill_defaults(&def);
    assert(def.keymap[0][3][12] == 0x00E5U && def.keymap[0][3][13] == 0x00E5U);
    assert(def.keymap[0][4][3] == 0x002CU && def.keymap[0][4][7] == 0x002CU && def.keymap[0][4][8] == 0x002CU);
    assert(def.keymap[0][4][6] == 0x0000U);
    assert(def.keymap[0][4][2] == 0x00E2U && def.keymap[0][4][9] == 0x00E6U);
    assert(def.keymap[0][4][10] == 0x5221U && def.keymap[0][4][11] == 0x5221U);
    assert(def.keymap[0][4][12] == 0x0065U && def.keymap[0][4][14] == 0x00E4U);

    for (i = 0UL; i < 3UL; ++i) {
        aud157_begin(&ctx, &pcfg, &ops, &db);
        s_a157_nkeys = 0U;
        aud157_key(4U, (uint8_t)cols[i], 1000UL, 4530UL);
        aud157_key(1U, 7U, 1030UL, 4530UL);
        ut = aud157_run(&ctx, &pcfg, &ops, &db, true, 0UL, 4530UL);
        assert(ut >= 4030UL && ut <= 4045UL);
    }

    aud157_begin(&ctx, &pcfg, &ops, &db);
    aud157_key(4U, 6U, 1000UL, 10000UL);
    aud157_key(1U, 7U, 1000UL, 10000UL);
    assert(aud157_run(&ctx, &pcfg, &ops, &db, true, 0UL, 10000UL) == 0UL);
    assert(ctx.state == PWR_STATE_SOFT_LOCK && !ctx.unlock_hold_active);

    aud157_begin(&ctx, &pcfg, &ops, &db);
    aud157_key(1U, 3U, 1000UL, 61000UL);
    aud157_expect_stuck_backoff(&ctx, &pcfg, &ops, &db, true, 61000UL);
}

static bool aud159_watchdog_run(bool progress) {
    const power_save_ops_t ops = s_ps_test_ops;
    power_save_cfg_t pcfg = { 50U, 0U, 300U, 20U, false };
    power_save_ctx_t ctx;
    power_save_inputs_t in;
    power_save_tick_out_t out;
    uint32_t t;

    power_save_init(&ctx, &pcfg, false, 0UL, &ops);
    s_ps_mock_wake_len = 0U;
    memset(&in, 0, sizeof(in));
    for (t = 1000UL; t <= 6000UL; t += 50UL) {
        in.now_ms = t;
        in.non_matrix_keep_awake = true;
        in.forward_progress = progress && (t < 6000UL);
        (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    }
    return ctx.forced_sleep_count > 0U;
}

static void test_aud159_active_indicator(void) {
    power_save_ops_t ops = s_ps_test_ops;
    power_save_cfg_t pcfg = { 50U, 0U, 300U, 20U, false };
    power_save_ctx_t ctx;
    matrix_debounce_t db;
    power_save_inputs_t in;
    power_save_tick_out_t out;
    uint32_t stops;
    uint32_t ut;

    ops.stop_masked = aud157_stop_masked;
    ops.check_unlock_combo = aud157_check_unlock;
    aud157_begin(&ctx, &pcfg, &ops, &db);
    aud157_key(4U, 7U, 1000UL, 4500UL);
    aud157_key(1U, 7U, 1000UL, 4500UL);
    ut = aud157_run(&ctx, &pcfg, &ops, &db, true, 0UL, 4500UL);
    assert(ut >= 4000UL && ut <= 4005UL);
    assert(s_a157_out.indicate_active && s_a157_out.indicate_ms == LED_ACTIVE_INDICATION_MS);

    power_save_init(&ctx, &pcfg, false, 0UL, &ops);
    power_save_enter_soft_lock(&ctx, &ops);
    memset(&in, 0, sizeof(in));
    in.now_ms = 1000UL;
    in.vbus_present = true;
    assert(power_save_tick(&ctx, &pcfg, &in, &ops, &out));
    assert(ctx.state == PWR_STATE_USB_ACTIVE && out.indicate_active && out.indicate_ms == LED_ACTIVE_INDICATION_MS);

    ops = s_ps_test_ops;
    power_save_init(&ctx, &pcfg, false, 0UL, &ops);
    memset(&in, 0, sizeof(in));
    in.now_ms = 1000UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 1U;
    assert(power_save_tick(&ctx, &pcfg, &in, &ops, &out));
    assert(ctx.stop_count == 1U && !out.indicate_active && out.indicate_ms == 0U);

    power_save_init(&ctx, &pcfg, false, 0UL, &ops);
    memset(&in, 0, sizeof(in));
    in.now_ms = 1000UL;
    s_ps_mock_wake_seq[0] = WAKE_SRC_RTC;
    s_ps_mock_wake_seq[1] = WAKE_SRC_KEY;
    s_ps_mock_wake_idx = 0U;
    s_ps_mock_wake_len = 2U;
    assert(power_save_tick(&ctx, &pcfg, &in, &ops, &out));
    assert(ctx.deep_sleep_count == 1U && out.indicate_active && out.indicate_ms == LED_WAKE_INDICATION_MS);

    power_save_init(&ctx, &pcfg, true, 0UL, &ops);
    memset(&in, 0, sizeof(in));
    in.now_ms = 1000UL;
    in.vbus_present = true;
    in.usb_suspended = true;
    s_ps_mock_wake_len = 0U;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_SUSPENDED);
    in.usb_resume_signal = true;
    in.usb_suspended = false;
    in.now_ms = 1010UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(ctx.state == PWR_STATE_USB_ACTIVE && !out.indicate_active && out.indicate_ms == 0U);

    assert(aud159_watchdog_run(true) == false);
    assert(aud159_watchdog_run(false) == true);

    power_save_init(&ctx, &pcfg, false, 0UL, &ops);
    memset(&in, 0, sizeof(in));
    for (ut = 1000UL; ut <= 6000UL; ut += 50UL) {
        in.now_ms = ut;
        in.non_matrix_keep_awake = true;
        in.forward_progress = (ut < 6000UL);
        (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    }
    stops = ctx.stop_count;
    in.non_matrix_keep_awake = false;
    in.forward_progress = false;
    in.now_ms = 6050UL;
    (void)power_save_tick(&ctx, &pcfg, &in, &ops, &out);
    assert(ctx.stop_count == stops + 1U && ctx.forced_sleep_count == 0U);
}

static void test_mtkb60ble_board_pins_boot_and_app(void) {
    static const uint8_t rows[MATRIX_ROWS] = { PIN_ROW_0, PIN_ROW_1, PIN_ROW_2, PIN_ROW_3, PIN_ROW_4 };
    static const uint8_t cols[MATRIX_COLS] = {
        PIN_COL_0, PIN_COL_1, PIN_COL_2, PIN_COL_3, PIN_COL_4, PIN_COL_5, PIN_COL_6, PIN_COL_7,
        PIN_COL_8, PIN_COL_9, PIN_COL_10, PIN_COL_11, PIN_COL_12, PIN_COL_13, PIN_COL_14
    };
    static const uint8_t other[] = {
        PIN_VBUS_DET, PIN_LED_ESC, PIN_LED_CAPS, PIN_WK_PIN, PIN_HSE_IN, PIN_HSE_OUT,
        PA(9U), PA(10U), PA(11U), PA(12U), PA(13U), PA(14U)
    };
    bool used[256] = { false };
    size_t i;
    uint8_t uart_tx[64];
    uint16_t n;

    for (i = 0U; i < MATRIX_ROWS; ++i) {
        assert(!used[rows[i]]);
        used[rows[i]] = true;
    }
    for (i = 0U; i < MATRIX_COLS; ++i) {
        assert(!used[cols[i]]);
        used[cols[i]] = true;
    }
    for (i = 0U; i < sizeof(other); ++i) {
        assert(!used[other[i]]);
        used[other[i]] = true;
    }

    assert(BOOT_RAM_MAGIC_ADDR == 0x2000FC00UL);
    assert(BOOT_RAM_MAGIC_UF2 == 0xC220B134UL);
    assert(BOOT_STACK_MAX_ADDR <= 0x2000FBF0UL);
    assert(BOARD_VBUS_EXTI_MUXED == 1 && BOARD_WK_PULSE == 0);

    memset(&g_app, 0, sizeof(g_app));
    app_ctx_init();
    clock_test_set_millis(3000UL);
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
    assert(g_app.nv_def.magic == 0x4D543630UL && g_app.nv_def.layout_options == 0x0008U);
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

    (void)uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    app_handle_keymap_action_event(KC_USER_BT_CH1, millis(), true);
    assert(g_app.pwr.override == TRANSPORT_FORCE_BLE && wk_pin_is_high());
    n = uart_ble_test_take_tx(uart_tx, (uint16_t)sizeof(uart_tx));
    assert(n >= 11U && uart_tx[n - 10U] == 0x07U && uart_tx[n - 1U] == 0xFFU);
}

static uint8_t s_prog_stop_calls = 0U;
static uint16_t s_prog_stop_secs[4];
static uint32_t s_prog_stop_ret[4];
static uint8_t s_prog_relax_calls = 0U;
static bool s_prog_relax_log[4];
static uint8_t s_prog_sleep_calls = 0U;

static void prog_set_ble_relaxed(bool relaxed) {
    if (s_prog_relax_calls < 4U) {
        s_prog_relax_log[s_prog_relax_calls++] = relaxed;
    }
}

static void prog_sleep_wk_pin(uint32_t pulse_ms) {
    (void)pulse_ms;
    s_prog_sleep_calls++;
}

static uint32_t prog_stop_masked(bool arm_rtc, uint16_t sec, bool uart_wake, bool vbus_high, uint8_t rm, uint16_t cm) {
    uint8_t idx = s_prog_stop_calls;
    (void)arm_rtc;
    (void)uart_wake;
    (void)vbus_high;
    (void)rm;
    (void)cm;
    if (idx < 4U) {
        s_prog_stop_secs[idx] = sec;
        s_prog_stop_calls++;
        return s_prog_stop_ret[idx];
    }
    return WAKE_SRC_KEY;
}

static void test_progressive_sleep_and_fd03_read(void) {
    static const power_save_ops_t ops = {
        .sleep_wk_pin = prog_sleep_wk_pin,
        .set_ble_relaxed = prog_set_ble_relaxed,
        .stop_masked = prog_stop_masked
    };
    power_save_cfg_t cfg = { 50U, 60U, 600U, 20U, false };
    power_save_ctx_t ctx;
    power_save_inputs_t in;
    power_save_tick_out_t out;
    mtkb60ble_nv_config_t nv;
    vial_telemetry_view_t view;
    vial_actions_t act;
    uint8_t rx[32];
    uint8_t tx[32];

    memset(&in, 0, sizeof(in));
    in.now_ms = 100UL;
    s_prog_stop_calls = 0U;
    s_prog_relax_calls = 0U;
    s_prog_sleep_calls = 0U;
    s_prog_stop_ret[0] = WAKE_SRC_RTC;
    s_prog_stop_ret[1] = WAKE_SRC_KEY;
    power_save_init(&ctx, &cfg, false, 0UL, &ops);
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(s_prog_stop_calls == 2U && s_prog_stop_secs[0] == 60U && s_prog_stop_secs[1] == 540U);
    assert(s_prog_relax_calls == 2U && s_prog_relax_log[0] && !s_prog_relax_log[1]);
    assert(s_prog_sleep_calls == 0U && ctx.deep_sleep_count == 0UL && !ctx.ble_relaxed);

    s_prog_stop_calls = 0U;
    s_prog_relax_calls = 0U;
    s_prog_sleep_calls = 0U;
    s_prog_stop_ret[0] = WAKE_SRC_RTC;
    s_prog_stop_ret[1] = WAKE_SRC_RTC;
    s_prog_stop_ret[2] = WAKE_SRC_KEY;
    in.now_ms = 300UL;
    power_save_init(&ctx, &cfg, false, 200UL, &ops);
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(s_prog_stop_calls == 3U && s_prog_stop_secs[0] == 60U && s_prog_stop_secs[1] == 540U && s_prog_stop_secs[2] == 0U);
    assert(s_prog_relax_calls == 1U && s_prog_relax_log[0]);
    assert(s_prog_sleep_calls == 1U && ctx.deep_sleep_count == 1UL && !ctx.ble_relaxed);

    cfg.slow_idle_sec = 600U;
    cfg.deep_sleep_sec = 300U;
    s_prog_stop_calls = 0U;
    s_prog_relax_calls = 0U;
    s_prog_sleep_calls = 0U;
    s_prog_stop_ret[0] = WAKE_SRC_KEY;
    in.now_ms = 500UL;
    power_save_init(&ctx, &cfg, false, 400UL, &ops);
    assert(power_save_tick(&ctx, &cfg, &in, &ops, &out));
    assert(s_prog_stop_calls == 1U && s_prog_stop_secs[0] == 300U && s_prog_relax_calls == 0U);

    flash_store_fill_defaults(&nv);
    memset(&view, 0, sizeof(view));
    memset(&act, 0, sizeof(act));
    vial_hid_init();
    vial_hid_force_lock();
    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x03U;
    rx[2] = 0xFFU;
    rx[3] = 0xFFU;
    rx[4] = 0xFFU;
    rx[5] = 0xFFU;
    vial_hid_process_packet(rx, tx, &nv, &ctx, &view, &act);
    assert(tx[0] == 0xFDU && tx[1] == 0x03U);
    assert(((uint16_t)tx[5] | ((uint16_t)tx[6] << 8U)) == 600U);
    assert(((uint16_t)tx[12] | ((uint16_t)tx[13] << 8U)) == 60U);

    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x03U;
    rx[2] = 50U;
    rx[4] = 0x2CU;
    rx[5] = 0x01U;
    rx[6] = 20U;
    rx[8] = 0x07U;
    rx[9] = 5U;
    vial_hid_process_packet(rx, tx, &nv, &ctx, &view, &act);
    assert(tx[0] == 0xFFU && nv.deep_sleep_sec == 600U && nv.slow_idle_sec == 60U);
    memset(rx, 0, sizeof(rx));
    rx[0] = 0xFDU;
    rx[1] = 0x03U;
    rx[2] = 0xFFU;
    rx[3] = 0xFFU;
    vial_hid_process_packet(rx, tx, &nv, &ctx, &view, &act);
    assert(tx[0] == 0xFFU && nv.deep_sleep_sec == 600U && nv.slow_idle_sec == 60U);
}

int main(void) {
    test_crc32_mpeg2_vectors();
    test_image_check_verify();
    test_real_built_binary_verify();
    test_fault_guard_escalation();
    test_matrix_debounce_eager_and_symmetric();
    test_led_blink_timeline();
    test_keymap_latch_tap_rollover_and_specials();
    test_keymap_audit_regressions();
    test_clock_and_usb_host_stubs();
    test_rtc_lpm_and_adc_batt();
    test_power_save_6states_and_scenarios();
    test_power_save_wp03_regressions();
    test_flash_store_nv_v3();
    test_keymap_dynamic_engines();
    test_vial_hid_protocol_and_security();
    test_vial_hid_fuzz();
    test_uart_ble_driver();
    test_stop_exit_forces_uart_wake();
    test_ble_wake_and_query_gate();
    test_ble_bridge_protocol_and_fifo();
    test_usb_hid_8slot_fifo();
    test_dual_mode_s1_to_s7b_integration();
    test_audit_round3_regressions();
    test_mode_key_swallow_regressions();
    test_aud140_layer_hold_regressions();
    test_aud141_146_regressions();
    test_aud146_soft_lock_hold();
    test_aud146_real_debounce_unlock();
    test_aud150_soft_lock_output_gate();
    test_aud157_battery_unlock_window();
    test_aud158_unlock_columns_and_wake_keys();
    test_aud159_active_indicator();
    test_rf24_mode_protocol();
    test_rf24_window_pure();
    test_mtkb60ble_board_pins_boot_and_app();
    test_progressive_sleep_and_fd03_read();
    printf("test_firmware: PASS\n");
    return 0;
}
