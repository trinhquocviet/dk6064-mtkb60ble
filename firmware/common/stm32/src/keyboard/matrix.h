#ifndef KEYBOARD_MATRIX_H
#define KEYBOARD_MATRIX_H

#include <stdbool.h>
#include <stdint.h>
#include "board.h"

typedef struct {
    uint16_t raw_prev[MATRIX_ROWS];
    uint16_t debounced[MATRIX_ROWS];
    uint32_t last_change_ms[MATRIX_ROWS][MATRIX_COLS];
    uint16_t debouncing[MATRIX_ROWS];
    uint16_t eager_lock[MATRIX_ROWS];
} matrix_debounce_t;

void matrix_init(void);
void matrix_scan_raw(uint16_t raw_out[MATRIX_ROWS]);
void matrix_prepare_stop_wake_masked(uint8_t row_mask, uint16_t col_mask);
bool matrix_masked_row_high(uint8_t row_mask);
void matrix_restore_after_stop(void);
void matrix_debounce_init(matrix_debounce_t *db);
bool matrix_debounce_step(
    const uint16_t raw[MATRIX_ROWS],
    uint32_t now_ms,
    uint8_t debounce_ms,
    bool eager,
    matrix_debounce_t *db
);
bool matrix_any_debounced(const matrix_debounce_t *db);
bool matrix_is_debouncing(const matrix_debounce_t *db);

#endif
