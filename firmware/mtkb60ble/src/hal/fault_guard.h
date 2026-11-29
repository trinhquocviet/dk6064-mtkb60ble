#ifndef HAL_FAULT_GUARD_H
#define HAL_FAULT_GUARD_H

#include <stdbool.h>
#include <stdint.h>

/* Fault guard (plan D): any fault / unexpected IRQ records itself in RTC backup registers and resets.
 * FAULT_GUARD_LIMIT consecutive faults without a healthy run (FAULT_GUARD_HEALTHY_MS uptime) enter
 * PlumBootloader instead, so a crashing build always leaves a reachable /Volumes/STM32F4Plum.
 *   RTC->BKP1R = FAULT_GUARD_MAGIC | consecutive count (low 8 bits)
 *   RTC->BKP2R = IPSR of the last fault (exception number)
 *   RTC->BKP3R = stacked PC of the last fault
 *   RTC->BKP4R = total fault count since backup-domain reset
 */
#define FAULT_GUARD_MAGIC       0xFA170000UL
#define FAULT_GUARD_MAGIC_MASK  0xFFFF0000UL
#define FAULT_GUARD_LIMIT       3U
#define FAULT_GUARD_HEALTHY_MS  10000U

/* Pure state step (host-tested): returns new BKP1R value, sets *enter_bootloader. */
uint32_t fault_guard_step(uint32_t bkp1r, bool *enter_bootloader);
uint8_t  fault_guard_count(uint32_t bkp1r);

#ifndef HOST_TEST
void fault_guard_mark_healthy(void);
void fault_guard_get_last(uint8_t *consecutive, uint32_t *ipsr, uint32_t *pc, uint32_t *total);
#endif

#endif /* HAL_FAULT_GUARD_H */
