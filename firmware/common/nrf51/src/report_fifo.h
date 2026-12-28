#ifndef REPORT_FIFO_H
#define REPORT_FIFO_H

#include <stdbool.h>
#include <stdint.h>

#define REPORT_FIFO_CAP 64U
#define REPORT_FIFO_REPORT_LEN 8U
#define REPORT_HOLD_CONS_LEN 2U
#define REPORT_HOLD_KIND_KBD 0U
#define REPORT_HOLD_KIND_CONS 1U
#define REPORT_HOLD_KIND_SYS 2U

typedef struct {
    uint8_t rep[REPORT_FIFO_CAP][REPORT_FIFO_REPORT_LEN];
    uint32_t at[REPORT_FIFO_CAP];
    uint8_t head;
    uint8_t len;
} report_fifo_t;

typedef struct {
    bool on;
    uint8_t data[REPORT_HOLD_CONS_LEN];
    uint32_t at;
} report_slot_t;

typedef struct {
    report_fifo_t kbd;
    report_slot_t cons;
    report_slot_t sys;
} report_hold_t;

typedef bool (*report_send_fn)(void *ctx, uint8_t kind, const uint8_t *data, uint8_t len);

void report_fifo_clear(report_fifo_t *f);
uint8_t report_fifo_len(const report_fifo_t *f);
bool report_fifo_push(report_fifo_t *f, const uint8_t rep[REPORT_FIFO_REPORT_LEN], uint32_t now);
bool report_fifo_front(const report_fifo_t *f, uint8_t out[REPORT_FIFO_REPORT_LEN]);
uint32_t report_fifo_front_at(const report_fifo_t *f);
void report_fifo_pop(report_fifo_t *f);
void report_fifo_drop_expired(report_fifo_t *f, uint32_t now);

void report_hold_clear(report_hold_t *h);
bool report_hold_pending(const report_hold_t *h);
void report_hold_set_slot(report_slot_t *s, const uint8_t data[REPORT_HOLD_CONS_LEN], uint32_t now);
bool report_hold_oldest(const report_hold_t *h, uint32_t now, uint32_t *at);
void report_hold_flush(report_hold_t *h, uint32_t now, bool ready, bool allowed, report_send_fn send, void *ctx);

#endif
