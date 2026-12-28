#ifndef HAL_FAULT_GUARD_H
#define HAL_FAULT_GUARD_H

#include <stdint.h>

#define FAULT_GUARD_MAGIC 0xFA170000UL
#define FAULT_GUARD_MAX_CONSECUTIVE 3U

typedef struct {
    uint32_t magic_consec;
    uint32_t ipsr;
    uint32_t pc;
    uint32_t total_count;
} fault_guard_snapshot_t;

void fault_guard_handler_c(const uint32_t *frame);
void fault_guard_mark_healthy(void);
void fault_guard_read(fault_guard_snapshot_t *out);

#ifdef HOST_TEST
void fault_guard_test_reset(void);
uint32_t fault_guard_test_reset_calls(void);
uint32_t fault_guard_test_uf2_calls(void);
#endif

#endif
