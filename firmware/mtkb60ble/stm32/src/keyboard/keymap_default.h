#ifndef KEYBOARD_KEYMAP_DEFAULT_H
#define KEYBOARD_KEYMAP_DEFAULT_H

static void fill_alpha_row(mtkb60ble_nv_config_t *cfg, uint8_t r, const char *letters, uint8_t start_col, uint8_t len) {
    uint8_t i;

    for (i = 0U; i < len; ++i) {
        char ch = letters[i];
        cfg->keymap[0][r][start_col + i] = (uint16_t)(0x0004U + (uint16_t)(ch - 'a'));
    }
}

static void populate_default_layers(mtkb60ble_nv_config_t *cfg) {
    uint8_t l;
    uint8_t r;
    uint8_t c;

    for (l = 0U; l < KEYMAP_LAYERS; ++l) {
        for (r = 0U; r < MATRIX_ROWS; ++r) {
            for (c = 0U; c < MATRIX_COLS; ++c) {
                cfg->keymap[l][r][c] = (l == 0U) ? 0x0000U : 0x0001U;
            }
        }
    }

    cfg->keymap[0][0][0] = 0x0029U;
    for (c = 1U; c <= 9U; ++c) {
        cfg->keymap[0][0][c] = (uint16_t)(0x001DU + c);
    }
    cfg->keymap[0][0][10] = 0x0027U;
    cfg->keymap[0][0][11] = 0x002DU;
    cfg->keymap[0][0][12] = 0x002EU;
    cfg->keymap[0][0][13] = 0x002AU;
    cfg->keymap[0][0][14] = 0x002AU;

    cfg->keymap[0][1][0] = 0x002BU;
    fill_alpha_row(cfg, 1U, "qwertyuiop", 1U, 10U);
    cfg->keymap[0][1][11] = 0x002FU;
    cfg->keymap[0][1][12] = 0x0030U;
    cfg->keymap[0][1][13] = 0x0031U;

    cfg->keymap[0][2][0] = 0x0039U;
    fill_alpha_row(cfg, 2U, "asdfghjkl", 1U, 9U);
    cfg->keymap[0][2][10] = 0x0033U;
    cfg->keymap[0][2][11] = 0x0034U;
    cfg->keymap[0][2][12] = 0x0032U;
    cfg->keymap[0][2][13] = 0x0028U;

    cfg->keymap[0][3][0] = 0x00E1U;
    cfg->keymap[0][3][1] = 0x0064U;
    fill_alpha_row(cfg, 3U, "zxcvbnm", 2U, 7U);
    cfg->keymap[0][3][9] = 0x0036U;
    cfg->keymap[0][3][10] = 0x0037U;
    cfg->keymap[0][3][11] = 0x0038U;
    cfg->keymap[0][3][12] = 0x00E5U;
    cfg->keymap[0][3][13] = 0x00E5U;
    cfg->keymap[0][3][14] = 0x5221U;

    cfg->keymap[0][4][0] = 0x00E0U;
    cfg->keymap[0][4][1] = 0x00E3U;
    cfg->keymap[0][4][2] = 0x00E2U;
    cfg->keymap[0][4][3] = 0x002CU;
    cfg->keymap[0][4][7] = 0x002CU;
    cfg->keymap[0][4][8] = 0x002CU;
    cfg->keymap[0][4][9] = 0x00E6U;
    cfg->keymap[0][4][10] = 0x5221U;
    cfg->keymap[0][4][11] = 0x5221U;
    cfg->keymap[0][4][12] = 0x0065U;
    cfg->keymap[0][4][14] = 0x00E4U;

    cfg->keymap[1][0][0] = 0x0035U;
    for (c = 1U; c <= 12U; ++c) {
        cfg->keymap[1][0][c] = (uint16_t)(0x0039U + c);
    }
    cfg->keymap[1][0][13] = 0x004CU;
    cfg->keymap[1][0][14] = 0x004CU;

    cfg->keymap[1][1][1] = 0x7E00U;
    cfg->keymap[1][1][2] = 0x7E01U;
    cfg->keymap[1][1][3] = 0x7E02U;
    cfg->keymap[1][1][4] = 0x7E03U;
    cfg->keymap[1][1][5] = 0x7E08U;
    cfg->keymap[1][1][6] = 0x7E09U;
    cfg->keymap[1][1][7] = 0x7E04U;
    cfg->keymap[1][1][8] = 0x7E06U;
    cfg->keymap[1][1][9] = 0x7E07U;
    cfg->keymap[1][1][10] = 0x7E12U;
    cfg->keymap[1][1][11] = 0x7E11U;
    cfg->keymap[1][1][12] = 0x7C00U;
    cfg->keymap[1][1][13] = 0x7C03U;

    cfg->keymap[1][2][1] = 0x00AEU;
    cfg->keymap[1][2][2] = 0x00AAU;
    cfg->keymap[1][2][3] = 0x00A9U;
    cfg->keymap[1][2][4] = 0x00A8U;
    cfg->keymap[1][2][11] = 0x0052U;
    cfg->keymap[1][3][1] = 0x7E0AU;
    cfg->keymap[1][3][2] = 0x7E0BU;
    cfg->keymap[1][3][3] = 0x7E0CU;
    cfg->keymap[1][3][4] = 0x7E0DU;
    cfg->keymap[1][3][5] = 0x7E0EU;
    cfg->keymap[1][3][6] = 0x7E0FU;
    cfg->keymap[1][3][7] = 0x7E10U;
    cfg->keymap[1][3][10] = 0x0051U;
    cfg->keymap[1][3][11] = 0x0050U;
    cfg->keymap[1][3][13] = 0x004FU;
}

#endif
