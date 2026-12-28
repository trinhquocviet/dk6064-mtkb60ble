#include "hal/fault_guard.h"
#include "hal/bootloader.h"

#ifndef HOST_TEST
#include "stm32f4xx.h"
#else
static uint32_t s_test_bkp[4];
static uint32_t s_test_reset_calls;
static uint32_t s_test_uf2_calls;

void fault_guard_test_reset(void) {
    uint32_t i;

    for (i = 0U; i < 4U; ++i) {
        s_test_bkp[i] = 0UL;
    }
    s_test_reset_calls = 0UL;
    s_test_uf2_calls = 0UL;
}

uint32_t fault_guard_test_reset_calls(void) {
    return s_test_reset_calls;
}

uint32_t fault_guard_test_uf2_calls(void) {
    return s_test_uf2_calls;
}
#endif

static void bkp_unlock(void) {
#ifndef HOST_TEST
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    __DSB();
    PWR->CR |= PWR_CR_DBP;
    __DSB();
#endif
}

static uint32_t bkp_read(uint32_t idx) {
#ifdef HOST_TEST
    return s_test_bkp[idx];
#else
    volatile uint32_t *regs = &RTC->BKP1R;
    return regs[idx];
#endif
}

static void bkp_write(uint32_t idx, uint32_t val) {
#ifdef HOST_TEST
    s_test_bkp[idx] = val;
#else
    volatile uint32_t *regs = &RTC->BKP1R;
    regs[idx] = val;
#endif
}

void fault_guard_handler_c(const uint32_t *frame) {
    uint32_t bkp1;
    uint32_t consec = 0UL;
    uint32_t total;
    uint32_t pc = 0UL;
    uint32_t ipsr = 0UL;

    bkp_unlock();
    bkp1 = bkp_read(0U);
    if ((bkp1 & 0xFFFF0000UL) == FAULT_GUARD_MAGIC) {
        consec = bkp1 & 0x0000FFFFUL;
    }
    if (consec < 0x0000FFFFUL) {
        consec++;
    }
    total = bkp_read(3U) + 1UL;
    if (frame != 0) {
        pc = frame[6];
    }
#ifdef HOST_TEST
    if (frame != 0) {
        ipsr = frame[7] & 0x1FFUL;
    }
#else
    ipsr = __get_IPSR();
#endif
    bkp_write(0U, FAULT_GUARD_MAGIC | consec);
    bkp_write(1U, ipsr);
    bkp_write(2U, pc);
    bkp_write(3U, total);
    if (consec >= FAULT_GUARD_MAX_CONSECUTIVE) {
#ifdef HOST_TEST
        s_test_uf2_calls++;
#else
        bootloader_jump_uf2();
#endif
    } else {
#ifdef HOST_TEST
        s_test_reset_calls++;
#else
        NVIC_SystemReset();
#endif
    }
}

void fault_guard_mark_healthy(void) {
    bkp_unlock();
    bkp_write(0U, FAULT_GUARD_MAGIC);
}

void fault_guard_read(fault_guard_snapshot_t *out) {
    if (out == 0) {
        return;
    }
    out->magic_consec = bkp_read(0U);
    out->ipsr = bkp_read(1U);
    out->pc = bkp_read(2U);
    out->total_count = bkp_read(3U);
}
