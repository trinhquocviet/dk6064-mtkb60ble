#include "keyboard/matrix.h"
#include <string.h>

#ifndef HOST_TEST
#include "hal/clock.h"
#include "hal/gpio.h"

static const uint8_t s_row_pins[MATRIX_ROWS] = {
    ROW_PIN_0, ROW_PIN_1, ROW_PIN_2, ROW_PIN_3, ROW_PIN_4
};

static const uint8_t s_col_pins[MATRIX_COLS] = {
    COL_PIN_0, COL_PIN_1, COL_PIN_2, COL_PIN_3, COL_PIN_4,
    COL_PIN_5, COL_PIN_6, COL_PIN_7, COL_PIN_8, COL_PIN_9,
    COL_PIN_10, COL_PIN_11, COL_PIN_12, COL_PIN_13, COL_PIN_14
};

void matrix_init(void) {
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        gpio_cfg(s_row_pins[r], GPIO_MODE_IN, GPIO_PULL_UP, GPIO_SPEED_LOW, 0U);
    }
    for (uint8_t c = 0; c < MATRIX_COLS; c++) {
        gpio_cfg(s_col_pins[c], GPIO_MODE_IN, GPIO_PULL_UP, GPIO_SPEED_LOW, 0U);
    }
}

void matrix_scan_raw(uint16_t raw_out[MATRIX_ROWS]) {
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        gpio_write(s_row_pins[r], false);
        gpio_cfg(s_row_pins[r], GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        delay_us(30U);

        uint16_t row_bits = 0U;
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if (!gpio_read(s_col_pins[c])) {
                row_bits |= (uint16_t)(1U << c);
            }
        }
        raw_out[r] = row_bits;

        /* Release row back to input pull-up and let columns charge back HIGH before next row */
        gpio_cfg(s_row_pins[r], GPIO_MODE_IN, GPIO_PULL_UP, GPIO_SPEED_LOW, 0U);
        delay_us(20U);
    }
}

void matrix_prepare_stop_wake_masked(uint8_t row_mask, uint16_t col_mask) {
    for (uint8_t c = 0; c < MATRIX_COLS; c++) {
        if ((col_mask & (uint16_t)(1U << c)) != 0U) {
            gpio_cfg(s_col_pins[c], GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
            gpio_write(s_col_pins[c], true);
        } else {
            gpio_cfg(s_col_pins[c], GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        }
    }
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        if ((row_mask & (uint8_t)(1U << r)) != 0U) {
            gpio_cfg(s_row_pins[r], GPIO_MODE_IN, GPIO_PULL_DOWN, GPIO_SPEED_LOW, 0U);
        } else {
            gpio_cfg(s_row_pins[r], GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        }
    }
    delay_us(10U);
}

void matrix_prepare_stop_wake(void) {
    matrix_prepare_stop_wake_masked(0x1FU, 0x7FFFU);
}

void matrix_restore_after_stop(void) {
    matrix_init();
}

bool matrix_masked_row_high(uint8_t row_mask) {
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        if ((row_mask & (uint8_t)(1U << r)) != 0U && gpio_read(s_row_pins[r])) {
            return true;
        }
    }
    return false;
}

bool matrix_any_row_high(void) {
    return matrix_masked_row_high(0x1FU);
}
#endif /* !HOST_TEST */

void matrix_debounce_init(matrix_debounce_t *db) {
    memset(db, 0, sizeof(*db));
}

bool matrix_debounce_step(const uint16_t raw_in[MATRIX_ROWS], uint32_t now_ms, matrix_debounce_t *db) {
    bool changed = false;

    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        uint16_t raw = raw_in[r];
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            uint16_t mask = (uint16_t)(1U << c);
            bool raw_bit = (raw & mask) != 0U;
            bool prev_raw = (db->raw_prev[r] & mask) != 0U;
            bool deb_bit = (db->debounced[r] & mask) != 0U;

            if (raw_bit != prev_raw) {
                db->last_change_ms[r][c] = now_ms;
                db->debouncing[r][c] = (raw_bit != deb_bit);
            } else if (db->debouncing[r][c]) {
                if ((uint32_t)(now_ms - db->last_change_ms[r][c]) >= DEBOUNCE_MS) {
                    db->debouncing[r][c] = false;
                    if (raw_bit != deb_bit) {
                        if (raw_bit) {
                            db->debounced[r] |= mask;
                        } else {
                            db->debounced[r] &= (uint16_t)~mask;
                        }
                        changed = true;
                    }
                }
            }
        }
        db->raw_prev[r] = raw;
    }

    return changed;
}

bool matrix_any_debounced(const matrix_debounce_t *db) {
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        if (db->debounced[r] != 0U) return true;
    }
    return false;
}

bool matrix_is_debouncing(const matrix_debounce_t *db) {
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if (db->debouncing[r][c]) return true;
        }
    }
    return false;
}
