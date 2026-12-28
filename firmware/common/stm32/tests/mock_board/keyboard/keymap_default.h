#ifndef KEYBOARD_KEYMAP_DEFAULT_H
#define KEYBOARD_KEYMAP_DEFAULT_H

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
    cfg->keymap[0][0][1] = 0x0004U;
    cfg->keymap[0][0][2] = 0x0005U;
    cfg->keymap[0][1][7] = 0x0018U;
    cfg->keymap[0][2][13] = 0x0028U;
    cfg->keymap[0][4][3] = 0x002CU;
    cfg->keymap[0][4][7] = 0x002CU;
    cfg->keymap[0][4][8] = 0x002CU;
    cfg->keymap[1][1][12] = 0x7C00U;
    cfg->keymap[1][1][13] = 0x7C03U;
}

#endif
