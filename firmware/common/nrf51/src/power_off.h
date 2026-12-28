#ifndef POWER_OFF_H
#define POWER_OFF_H

#include <stdbool.h>
#include <stdint.h>

#include "board_nrf51.h"
#include "uart_proto.h"

#define POWER_OFF_FALLBACK_TICKS (3600UL * 1024UL)

#define POWER_OFF_DEBOUNCE_TICKS 21UL

typedef struct {
    bool low_debouncing;
    uint32_t low_start_tick;
    uint32_t sleep_attempts;
    uint32_t sleep_aborts;
} power_off_state_t;

void power_off_init(void);
uint32_t power_off_ticks(void);
void power_off_set_led(bool on);
void power_off_schedule_wake(uint32_t ticks_ahead);
void power_off_cancel_wake(void);
bool power_off_wk_is_high(void);

void power_off_sm_reset(power_off_state_t *st);
bool power_off_sm_step(
    power_off_state_t *st,
    bool wk_high,
    uint32_t now_tick,
    bool uart_idle,
    bool flash_busy,
    uint32_t *out_wake_ticks
);

bool power_off_should_sleep(bool uart_idle, bool flash_busy);
bool power_off_commit_system_off(void);
#if BOARD_WK_PULSE
bool power_off_pulse_on_cmd(const uart_cmd_t *cmd);
#endif
void power_off_abort_cleanup(void);

void GPIOTE_IRQHandler(void);
void RTC1_IRQHandler(void);

#ifdef HOST_TEST
void power_off_test_reset(void);
void power_off_test_set_wk(bool high);
void power_off_test_advance_ticks(uint32_t delta);
uint32_t power_off_test_system_off_calls(void);
bool power_off_test_led_state(void);
const power_off_state_t *power_off_test_state(void);
bool power_off_test_wake_armed_at(uint32_t *at);
void power_off_test_fire_wake(void);
#endif

#endif
