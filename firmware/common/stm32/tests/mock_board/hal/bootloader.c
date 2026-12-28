#include "hal/bootloader.h"
#include <stdint.h>

static uint32_t s_uf2_jumps = 0UL;
static uint32_t s_app_resets = 0UL;
static uint32_t s_bootmagic_calls = 0UL;

void bootloader_jump_uf2(void) {
    s_uf2_jumps++;
}

void bootloader_reset_app(void) {
    s_app_resets++;
}

void bootmagic_check(void) {
    s_bootmagic_calls++;
}

void mock_boot_reset(void) {
    s_uf2_jumps = 0UL;
    s_app_resets = 0UL;
    s_bootmagic_calls = 0UL;
}

uint32_t mock_boot_uf2_count(void) {
    return s_uf2_jumps;
}

uint32_t mock_boot_app_reset_count(void) {
    return s_app_resets;
}
