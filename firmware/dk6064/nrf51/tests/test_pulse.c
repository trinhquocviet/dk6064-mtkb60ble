#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ble_hid.h"
#include "board_nrf51.h"
#include "nrf.h"
#include "nrf_nvic.h"
#include "nrf_soc.h"
#include "power_off.h"
#include "uart_proto.h"

stub_gpio_t stub_gpio;
stub_gpiote_t stub_gpiote;
stub_rtc_t stub_rtc1;

static bool s_suspended;
static uint32_t s_rx_sense;
static uint32_t s_prepare;
static uint32_t s_resume;
static uint32_t s_off;
static uint32_t s_uart_init;
static bool s_pulse_during_deinit;

uint32_t sd_nvic_SetPriority(int irq, uint32_t priority) {
    (void)irq;
    (void)priority;
    return 0UL;
}

uint32_t sd_nvic_ClearPendingIRQ(int irq) {
    (void)irq;
    return 0UL;
}

uint32_t sd_nvic_EnableIRQ(int irq) {
    (void)irq;
    return 0UL;
}

uint32_t sd_nvic_SystemReset(void) {
    return 0UL;
}

uint32_t sd_power_system_off(void) {
    s_off++;
    return 0UL;
}

void nrf51_hal_system_off(void) {
    s_off++;
}

bool ble_hid_is_sd_enabled(void) {
    return true;
}

void ble_hid_prepare_sleep(void) {
    s_prepare++;
}

void ble_hid_resume_from_abort(void) {
    s_resume++;
}

bool uart_proto_is_suspended(void) {
    return s_suspended;
}

void uart_proto_on_rx_sense(void) {
    s_rx_sense++;
}

void uart_proto_init(void) {
    s_uart_init++;
}

void uart_proto_deinit(void) {
    if (s_pulse_during_deinit) {
        stub_gpiote.EVENTS_PORT = 1UL;
    }
}

static void reset_all(void) {
    memset(&stub_gpio, 0, sizeof(stub_gpio));
    memset(&stub_gpiote, 0, sizeof(stub_gpiote));
    memset(&stub_rtc1, 0, sizeof(stub_rtc1));
    s_suspended = false;
    s_rx_sense = 0UL;
    s_prepare = 0UL;
    s_resume = 0UL;
    s_off = 0UL;
    s_uart_init = 0UL;
    s_pulse_during_deinit = false;
    power_off_init();
}

static bool feed_cmd(uint8_t type) {
    uart_cmd_t cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.type = type;
    return power_off_pulse_on_cmd(&cmd);
}

static void pulse_irq(void) {
    stub_gpiote.EVENTS_PORT = 1UL;
    GPIOTE_IRQHandler();
    assert(stub_gpiote.EVENTS_PORT == 0UL);
}

static void test_board_pins(void) {
    assert(PIN_UART_TX == 11U && PIN_UART_RX == 9U && PIN_WK == 0U);
    reset_all();
    assert(((stub_gpio.PIN_CNF[PIN_WK] & GPIO_PIN_CNF_SENSE_Msk) >> GPIO_PIN_CNF_SENSE_Pos) ==
           GPIO_PIN_CNF_SENSE_High);
    assert(((stub_gpio.PIN_CNF[PIN_WK] & GPIO_PIN_CNF_PULL_Msk) >> GPIO_PIN_CNF_PULL_Pos) ==
           GPIO_PIN_CNF_PULL_Disabled);
}

static void test_sleep_frame_sleeps_when_idle(void) {
    reset_all();
    assert(!power_off_should_sleep(true, false));
    assert(!feed_cmd((uint8_t)UART_MSG_KEYBOARD));
    assert(!power_off_should_sleep(true, false));
    assert(feed_cmd((uint8_t)UART_MSG_SLEEP));
    assert(!power_off_should_sleep(false, false));
    assert(!power_off_should_sleep(true, true));
    assert(power_off_should_sleep(true, false));
    assert(power_off_commit_system_off());
    assert(s_off == 1UL);
    assert(((stub_gpio.PIN_CNF[PIN_WK] & GPIO_PIN_CNF_SENSE_Msk) >> GPIO_PIN_CNF_SENSE_Pos) ==
           GPIO_PIN_CNF_SENSE_High);
}

static void test_pulse_or_command_cancels_sleep(void) {
    reset_all();
    assert(feed_cmd((uint8_t)UART_MSG_SLEEP));
    pulse_irq();
    assert(!power_off_should_sleep(true, false));

    assert(feed_cmd((uint8_t)UART_MSG_SLEEP));
    assert(!feed_cmd((uint8_t)UART_MSG_KEYBOARD));
    assert(!power_off_should_sleep(true, false));

    assert(feed_cmd((uint8_t)UART_MSG_SLEEP));
    assert(power_off_should_sleep(true, false));
    stub_gpio.IN = 1UL << PIN_WK;
    assert(!power_off_commit_system_off());
    assert(s_off == 0UL);
    stub_gpio.IN = 0UL;
    assert(!power_off_should_sleep(true, false));

    assert(feed_cmd((uint8_t)UART_MSG_SLEEP));
    s_pulse_during_deinit = true;
    assert(!power_off_commit_system_off());
    assert(s_off == 0UL && s_uart_init == 1UL);
    assert(stub_gpiote.EVENTS_PORT == 0UL);
}

static void test_uart_wake_edge_is_not_a_pulse(void) {
    reset_all();
    stub_rtc1.COUNTER = POWER_OFF_FALLBACK_TICKS - 1UL;
    s_suspended = true;
    pulse_irq();
    assert(s_rx_sense == 1UL);
    assert(!power_off_should_sleep(true, false));
    stub_rtc1.COUNTER = POWER_OFF_FALLBACK_TICKS;
    assert(!power_off_should_sleep(true, false));
    assert(s_prepare == 1UL && !power_off_wk_is_high());
}

static void test_lost_sleep_frame_fallback_and_resume(void) {
    reset_all();
    stub_rtc1.COUNTER = POWER_OFF_FALLBACK_TICKS;
    assert(!power_off_should_sleep(true, false));
    assert(s_prepare == 1UL && !power_off_wk_is_high());
    assert(!power_off_should_sleep(true, false));
    assert(s_prepare == 1UL);
    pulse_irq();
    assert(!power_off_should_sleep(true, false));
    assert(s_resume == 1UL && power_off_wk_is_high());
    assert(s_prepare == 1UL);
}

int main(void) {
    test_board_pins();
    test_sleep_frame_sleeps_when_idle();
    test_pulse_or_command_cancels_sleep();
    test_uart_wake_edge_is_not_a_pulse();
    test_lost_sleep_frame_fallback_and_resume();
    printf("test_pulse (dk6064): PASS\n");
    return 0;
}
