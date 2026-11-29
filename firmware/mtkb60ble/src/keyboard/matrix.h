#ifndef KEYBOARD_MATRIX_H
#define KEYBOARD_MATRIX_H

#include <stdbool.h>
#include <stdint.h>
#include "board_mtkb60ble.h"

typedef struct {
    uint16_t raw_prev[MATRIX_ROWS];
    uint16_t debounced[MATRIX_ROWS];
    uint32_t last_change_ms[MATRIX_ROWS][MATRIX_COLS];
    bool     debouncing[MATRIX_ROWS][MATRIX_COLS];
} matrix_debounce_t;

void matrix_init(void);
void matrix_scan_raw(uint16_t raw_out[MATRIX_ROWS]);
void matrix_debounce_init(matrix_debounce_t *db);
bool matrix_debounce_step(const uint16_t raw_in[MATRIX_ROWS], uint32_t now_ms, matrix_debounce_t *db);
bool matrix_any_debounced(const matrix_debounce_t *db);
bool matrix_is_debouncing(const matrix_debounce_t *db);

void matrix_prepare_stop_wake(void);
void matrix_prepare_stop_wake_masked(uint8_t row_mask, uint16_t col_mask);
void matrix_restore_after_stop(void);
bool matrix_any_row_high(void);
bool matrix_masked_row_high(uint8_t row_mask);

#endif /* KEYBOARD_MATRIX_H */
