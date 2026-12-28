#include "keyboard/matrix.h"
#include "hal/clock.h"
#include "hal/gpio.h"

#define MATRIX_SETTLE_US 10U
#define MATRIX_RECOVERY_US 20U

typedef struct {
    uint8_t rows[MATRIX_ROWS];
    uint8_t cols[MATRIX_COLS];
} matrix_pin_map_t;

static const matrix_pin_map_t s_pins = {
    .rows = { PIN_ROW_0, PIN_ROW_1, PIN_ROW_2, PIN_ROW_3, PIN_ROW_4 },
    .cols = {
        PIN_COL_0, PIN_COL_1, PIN_COL_2, PIN_COL_3, PIN_COL_4,
        PIN_COL_5, PIN_COL_6, PIN_COL_7, PIN_COL_8, PIN_COL_9,
        PIN_COL_10, PIN_COL_11, PIN_COL_12, PIN_COL_13, PIN_COL_14
    }
};

void matrix_init(void) {
    uint8_t i;

    for (i = 0U; i < MATRIX_ROWS; ++i) {
        gpio_cfg(s_pins.rows[i], GPIO_MODE_IN, GPIO_PULL_UP, GPIO_SPEED_LOW, 0U);
    }
    for (i = 0U; i < MATRIX_COLS; ++i) {
        gpio_cfg(s_pins.cols[i], GPIO_MODE_IN, GPIO_PULL_UP, GPIO_SPEED_LOW, 0U);
    }
}

void matrix_scan_raw(uint16_t raw_out[MATRIX_ROWS]) {
    uint8_t r;
    uint8_t c;

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        uint16_t row_bits = 0U;

        gpio_write(s_pins.rows[r], false);
        gpio_cfg(s_pins.rows[r], GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        delay_us(MATRIX_SETTLE_US);
        for (c = 0U; c < MATRIX_COLS; ++c) {
            if (!gpio_read(s_pins.cols[c])) {
                row_bits |= (uint16_t)(1U << c);
            }
        }
        gpio_cfg(s_pins.rows[r], GPIO_MODE_IN, GPIO_PULL_UP, GPIO_SPEED_LOW, 0U);
        delay_us(MATRIX_RECOVERY_US);
        raw_out[r] = row_bits;
    }
}

void matrix_prepare_stop_wake_masked(uint8_t row_mask, uint16_t col_mask) {
    uint8_t i;

    for (i = 0U; i < MATRIX_COLS; ++i) {
        if ((col_mask & (uint16_t)(1U << i)) != 0U) {
            gpio_write(s_pins.cols[i], true);
            gpio_cfg(s_pins.cols[i], GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        } else {
            gpio_cfg(s_pins.cols[i], GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        }
    }
    for (i = 0U; i < MATRIX_ROWS; ++i) {
        if ((row_mask & (uint8_t)(1U << i)) != 0U) {
            gpio_cfg(s_pins.rows[i], GPIO_MODE_IN, GPIO_PULL_DOWN, GPIO_SPEED_LOW, 0U);
        } else {
            gpio_cfg(s_pins.rows[i], GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        }
    }
    delay_us(50U);
}

bool matrix_masked_row_high(uint8_t row_mask) {
    uint8_t r;

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (((row_mask & (uint8_t)(1U << r)) != 0U) && gpio_read(s_pins.rows[r])) {
            return true;
        }
    }
    return false;
}

void matrix_restore_after_stop(void) {
    matrix_init();
}

void matrix_debounce_init(matrix_debounce_t *db) {
    uint8_t r;
    uint8_t c;

    if (db == 0) {
        return;
    }
    for (r = 0U; r < MATRIX_ROWS; ++r) {
        db->raw_prev[r] = 0U;
        db->debounced[r] = 0U;
        db->debouncing[r] = 0U;
        db->eager_lock[r] = 0U;
        for (c = 0U; c < MATRIX_COLS; ++c) {
            db->last_change_ms[r][c] = 0UL;
        }
    }
}

bool matrix_debounce_step(
    const uint16_t raw[MATRIX_ROWS],
    uint32_t now_ms,
    uint8_t debounce_ms,
    bool eager,
    matrix_debounce_t *db
) {
    uint8_t r;
    uint8_t c;
    uint32_t win_ms = (uint32_t)debounce_ms;
    bool changed = false;

    if (win_ms < 1UL) {
        win_ms = 1UL;
    } else if (win_ms > 20UL) {
        win_ms = 20UL;
    }

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (raw[r] == db->raw_prev[r] && raw[r] == db->debounced[r]
         && db->debouncing[r] == 0U && db->eager_lock[r] == 0U) {
            continue;
        }
        for (c = 0U; c < MATRIX_COLS; ++c) {
            uint16_t mask = (uint16_t)(1U << c);
            bool cur_raw = (raw[r] & mask) != 0U;
            bool prev_raw = (db->raw_prev[r] & mask) != 0U;
            bool cur_deb = (db->debounced[r] & mask) != 0U;
            bool is_deb = (db->debouncing[r] & mask) != 0U;
            bool in_eager = (db->eager_lock[r] & mask) != 0U;

            if (eager) {
                if (in_eager) {
                    if ((now_ms - db->last_change_ms[r][c]) >= win_ms) {
                        db->eager_lock[r] &= (uint16_t)~mask;
                        if (!cur_raw) {
                            db->last_change_ms[r][c] = now_ms;
                            db->debouncing[r] |= mask;
                        } else {
                            db->debouncing[r] &= (uint16_t)~mask;
                        }
                    }
                } else if (!cur_deb) {
                    if (cur_raw) {
                        db->debounced[r] |= mask;
                        db->debouncing[r] |= mask;
                        db->eager_lock[r] |= mask;
                        db->last_change_ms[r][c] = now_ms;
                        changed = true;
                    }
                } else {
                    if (cur_raw != prev_raw) {
                        db->last_change_ms[r][c] = now_ms;
                        if (!cur_raw) {
                            db->debouncing[r] |= mask;
                        } else {
                            db->debouncing[r] &= (uint16_t)~mask;
                        }
                    } else if (!cur_raw) {
                        if ((now_ms - db->last_change_ms[r][c]) >= win_ms) {
                            db->debounced[r] &= (uint16_t)~mask;
                            db->debouncing[r] &= (uint16_t)~mask;
                            changed = true;
                        } else {
                            db->debouncing[r] |= mask;
                        }
                    } else if (is_deb) {
                        db->debouncing[r] &= (uint16_t)~mask;
                    }
                }
            } else {
                db->eager_lock[r] &= (uint16_t)~mask;
                if (cur_raw != prev_raw) {
                    db->last_change_ms[r][c] = now_ms;
                    if (cur_raw != cur_deb) {
                        db->debouncing[r] |= mask;
                    } else {
                        db->debouncing[r] &= (uint16_t)~mask;
                    }
                } else if (cur_raw != cur_deb) {
                    if ((now_ms - db->last_change_ms[r][c]) >= win_ms) {
                        if (cur_raw) {
                            db->debounced[r] |= mask;
                        } else {
                            db->debounced[r] &= (uint16_t)~mask;
                        }
                        db->debouncing[r] &= (uint16_t)~mask;
                        changed = true;
                    } else {
                        db->debouncing[r] |= mask;
                    }
                } else {
                    db->debouncing[r] &= (uint16_t)~mask;
                }
            }

            if (cur_raw) {
                db->raw_prev[r] |= mask;
            } else {
                db->raw_prev[r] &= (uint16_t)~mask;
            }
        }
    }
    return changed;
}

bool matrix_any_debounced(const matrix_debounce_t *db) {
    uint8_t r;

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (db->debounced[r] != 0U) {
            return true;
        }
    }
    return false;
}

bool matrix_is_debouncing(const matrix_debounce_t *db) {
    uint8_t r;

    for (r = 0U; r < MATRIX_ROWS; ++r) {
        if (db->debouncing[r] != 0U) {
            return true;
        }
    }
    return false;
}
