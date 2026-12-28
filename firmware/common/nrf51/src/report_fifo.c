#include "report_fifo.h"

#include <string.h>

#include "policy.h"

static void slot_release(report_slot_t *s) {
    memset(s->data, 0, REPORT_HOLD_CONS_LEN);
    s->at = 0UL;
    s->on = false;
}

static void slot_expire(report_slot_t *s, uint32_t now) {
    if (s->on && policy_report_expired(now, s->at)) {
        slot_release(s);
    }
}

void report_fifo_clear(report_fifo_t *f) {
    if (f != 0) {
        memset(f->rep, 0, sizeof(f->rep));
        memset(f->at, 0, sizeof(f->at));
        f->head = 0U;
        f->len = 0U;
    }
}

uint8_t report_fifo_len(const report_fifo_t *f) {
    return (f != 0) ? f->len : 0U;
}

bool report_fifo_push(report_fifo_t *f, const uint8_t rep[REPORT_FIFO_REPORT_LEN], uint32_t now) {
    uint8_t idx;

    if (f == 0 || rep == 0) {
        return false;
    }
    if (f->len >= REPORT_FIFO_CAP) {
        idx = (uint8_t)((f->head + f->len - 1U) % REPORT_FIFO_CAP);
        memcpy(f->rep[idx], rep, REPORT_FIFO_REPORT_LEN);
        f->at[idx] = now;
        return false;
    }
    idx = (uint8_t)((f->head + f->len) % REPORT_FIFO_CAP);
    memcpy(f->rep[idx], rep, REPORT_FIFO_REPORT_LEN);
    f->at[idx] = now;
    f->len++;
    return true;
}

bool report_fifo_front(const report_fifo_t *f, uint8_t out[REPORT_FIFO_REPORT_LEN]) {
    if (f == 0 || out == 0 || f->len == 0U) {
        return false;
    }
    memcpy(out, f->rep[f->head], REPORT_FIFO_REPORT_LEN);
    return true;
}

uint32_t report_fifo_front_at(const report_fifo_t *f) {
    return (f != 0 && f->len != 0U) ? f->at[f->head] : 0UL;
}

void report_fifo_pop(report_fifo_t *f) {
    if (f == 0 || f->len == 0U) {
        return;
    }
    memset(f->rep[f->head], 0, REPORT_FIFO_REPORT_LEN);
    f->at[f->head] = 0UL;
    f->head = (uint8_t)((f->head + 1U) % REPORT_FIFO_CAP);
    f->len--;
}

void report_fifo_drop_expired(report_fifo_t *f, uint32_t now) {
    while (f != 0 && f->len > 1U && policy_report_expired(now, f->at[f->head])) {
        report_fifo_pop(f);
    }
}

void report_hold_clear(report_hold_t *h) {
    if (h != 0) {
        report_fifo_clear(&h->kbd);
        slot_release(&h->cons);
        slot_release(&h->sys);
    }
}

bool report_hold_pending(const report_hold_t *h) {
    return h != 0 && (h->kbd.len != 0U || h->cons.on || h->sys.on);
}

void report_hold_set_slot(report_slot_t *s, const uint8_t data[REPORT_HOLD_CONS_LEN], uint32_t now) {
    if (s != 0 && data != 0) {
        memcpy(s->data, data, REPORT_HOLD_CONS_LEN);
        s->at = now;
        s->on = true;
    }
}

bool report_hold_oldest(const report_hold_t *h, uint32_t now, uint32_t *at) {
    uint32_t best = 0UL;
    uint32_t best_age = 0UL;
    bool found = false;
    uint32_t cand[3];
    uint8_t n = 0U;

    if (h == 0 || at == 0) {
        return false;
    }
    if (h->kbd.len != 0U) {
        cand[n++] = h->kbd.at[h->kbd.head];
    }
    if (h->cons.on) {
        cand[n++] = h->cons.at;
    }
    if (h->sys.on) {
        cand[n++] = h->sys.at;
    }
    for (uint8_t i = 0U; i < n; i++) {
        uint32_t age = policy_ticks_since(now, cand[i]);
        if (!found || age > best_age) {
            best = cand[i];
            best_age = age;
            found = true;
        }
    }
    if (found) {
        *at = best;
    }
    return found;
}

void report_hold_flush(report_hold_t *h, uint32_t now, bool ready, bool allowed, report_send_fn send, void *ctx) {
    uint8_t rep[REPORT_FIFO_REPORT_LEN];

    if (h == 0 || send == 0) {
        return;
    }
    report_fifo_drop_expired(&h->kbd, now);
    slot_expire(&h->cons, now);
    slot_expire(&h->sys, now);
    if (!ready) {
        if (!allowed) {
            report_hold_clear(h);
        }
        return;
    }
    while (report_fifo_front(&h->kbd, rep)) {
        if (!send(ctx, REPORT_HOLD_KIND_KBD, rep, REPORT_FIFO_REPORT_LEN)) {
            break;
        }
        report_fifo_pop(&h->kbd);
    }
    if (h->cons.on && send(ctx, REPORT_HOLD_KIND_CONS, h->cons.data, REPORT_HOLD_CONS_LEN)) {
        slot_release(&h->cons);
    }
    if (h->sys.on && send(ctx, REPORT_HOLD_KIND_SYS, h->sys.data, REPORT_HOLD_CONS_LEN)) {
        slot_release(&h->sys);
    }
}
