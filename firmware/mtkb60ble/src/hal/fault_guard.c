#include "hal/fault_guard.h"

uint8_t fault_guard_count(uint32_t bkp1r) {
    if ((bkp1r & FAULT_GUARD_MAGIC_MASK) != FAULT_GUARD_MAGIC) {
        return 0U;
    }
    return (uint8_t)(bkp1r & 0xFFU);
}

uint32_t fault_guard_step(uint32_t bkp1r, bool *enter_bootloader) {
    uint32_t count = (uint32_t)fault_guard_count(bkp1r) + 1U;
    if (count >= FAULT_GUARD_LIMIT) {
        *enter_bootloader = true;
        return FAULT_GUARD_MAGIC; /* restart counting after the bootloader visit */
    }
    *enter_bootloader = false;
    return FAULT_GUARD_MAGIC | count;
}

#ifndef HOST_TEST
#include "board_mtkb60ble.h"
#include "stm32f4xx.h"

static void bkp_write_enable(void) {
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    PWR->CR |= PWR_CR_DBP;
}

/* Called from the naked shim with the active stack pointer (exception frame). Never returns. */
__attribute__((noreturn, used)) void fault_guard_handler_c(const uint32_t *frame) {
    __disable_irq();
    bkp_write_enable();

    bool enter_bl = false;
    RTC->BKP1R = fault_guard_step(RTC->BKP1R, &enter_bl);
    RTC->BKP2R = __get_IPSR();
    uint32_t sp = (uint32_t)frame;
    RTC->BKP3R = (sp >= 0x20000000UL && sp <= (MTKB60BLE_RAM_TOP - 32UL)) ? frame[6] : 0xFFFFFFFFUL;
    RTC->BKP4R = RTC->BKP4R + 1U;

    if (enter_bl) {
        *(volatile uint32_t *)MTKB60BLE_UF2_MAGIC_ADDR = MTKB60BLE_UF2_MAGIC_VAL;
    }
    __DSB();
    NVIC_SystemReset();
    while (1) {}
}

void fault_guard_mark_healthy(void) {
    if (fault_guard_count(RTC->BKP1R) != 0U) {
        bkp_write_enable();
        RTC->BKP1R = FAULT_GUARD_MAGIC;
    }
}

void fault_guard_get_last(uint8_t *consecutive, uint32_t *ipsr, uint32_t *pc, uint32_t *total) {
    *consecutive = fault_guard_count(RTC->BKP1R);
    *ipsr = RTC->BKP2R;
    *pc = RTC->BKP3R;
    *total = RTC->BKP4R;
}
#endif /* !HOST_TEST */
