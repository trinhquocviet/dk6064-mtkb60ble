#include "power_off.h"
#include "board_nrf51.h"
#include "policy.h"
#include "uart_proto.h"

#include <string.h>

static power_off_state_t s_pwr_st;
static wake_sched_t s_wake;

void power_off_sm_reset(power_off_state_t *st) {
    if (st == 0) {
        return;
    }
    memset(st, 0, sizeof(*st));
}

bool power_off_sm_step(
    power_off_state_t *st,
    bool wk_high,
    uint32_t now_tick,
    bool uart_idle,
    bool flash_busy,
    uint32_t *out_wake_ticks
) {
    uint32_t elapsed;

    if (out_wake_ticks != 0) {
        *out_wake_ticks = 0UL;
    }
    if (st == 0) {
        return false;
    }
    if (wk_high) {
        if (st->low_debouncing) {
            st->low_debouncing = false;
            st->sleep_aborts++;
        }
        return false;
    }
    if (!st->low_debouncing) {
        st->low_debouncing = true;
        st->low_start_tick = now_tick;
        if (out_wake_ticks != 0) {
            *out_wake_ticks = POWER_OFF_DEBOUNCE_TICKS;
        }
        return false;
    }
    elapsed = (now_tick - st->low_start_tick) & 0x00FFFFFFUL;
    if (elapsed < POWER_OFF_DEBOUNCE_TICKS) {
        if (out_wake_ticks != 0) {
            *out_wake_ticks = POWER_OFF_DEBOUNCE_TICKS - elapsed;
        }
        return false;
    }
    if (!uart_idle || flash_busy) {
        if (out_wake_ticks != 0) {
            *out_wake_ticks = 5UL;
        }
        return false;
    }
    st->sleep_attempts++;
    return true;
}

#ifndef HOST_TEST
#include "ble_hid.h"
#include "nrf.h"
#include "nrf_nvic.h"
#include "nrf_soc.h"
#if defined(ENABLE_RF24) && ENABLE_RF24
#include "nrf51_hal.h"
#endif

#if BOARD_WK_PULSE
#define WK_SENSE_ARMED GPIO_PIN_CNF_SENSE_High
#else
#define WK_SENSE_ARMED GPIO_PIN_CNF_SENSE_Low
#endif

static void hal_arm_wk_sense_low(void) {
    NRF_GPIO->PIN_CNF[PIN_WK] =
        (GPIO_PIN_CNF_DIR_Input << GPIO_PIN_CNF_DIR_Pos) |
        (GPIO_PIN_CNF_INPUT_Connect << GPIO_PIN_CNF_INPUT_Pos) |
        (GPIO_PIN_CNF_PULL_Disabled << GPIO_PIN_CNF_PULL_Pos) |
        (WK_SENSE_ARMED << GPIO_PIN_CNF_SENSE_Pos);
}

#if !BOARD_WK_PULSE
static void hal_disarm_wk_sense(void) {
    NRF_GPIO->PIN_CNF[PIN_WK] =
        (GPIO_PIN_CNF_DIR_Input << GPIO_PIN_CNF_DIR_Pos) |
        (GPIO_PIN_CNF_INPUT_Connect << GPIO_PIN_CNF_INPUT_Pos) |
        (GPIO_PIN_CNF_PULL_Disabled << GPIO_PIN_CNF_PULL_Pos) |
        (GPIO_PIN_CNF_SENSE_Disabled << GPIO_PIN_CNF_SENSE_Pos);
}
#endif

#if BOARD_WK_PULSE
static volatile bool s_pulse;
static volatile bool s_sleep_req;
static bool s_soft_idle;
static uint32_t s_alive;
#endif

static void hal_arm_wake_compare(uint32_t at) {
    NRF_RTC1->EVENTS_COMPARE[0] = 0UL;
    NRF_RTC1->CC[0] = at;
    NRF_RTC1->INTENSET = RTC_INTENSET_COMPARE0_Msk;
}

void power_off_init(void) {
    power_off_sm_reset(&s_pwr_st);
    wake_sched_cancel(&s_wake);

#if BOARD_NRF_LED
    NRF_GPIO->OUTCLR = (1UL << PIN_LED);
    NRF_GPIO->PIN_CNF[PIN_LED] =
        (GPIO_PIN_CNF_DIR_Output << GPIO_PIN_CNF_DIR_Pos) |
        (GPIO_PIN_CNF_INPUT_Disconnect << GPIO_PIN_CNF_INPUT_Pos);
#endif

    hal_arm_wk_sense_low();
    NRF_GPIOTE->INTENCLR = 0xFFFFFFFFUL;
    NRF_GPIOTE->EVENTS_PORT = 0UL;
    NRF_GPIOTE->INTENSET = GPIOTE_INTENSET_PORT_Msk;

    (void)sd_nvic_SetPriority(GPIOTE_IRQn, APP_IRQ_PRIORITY_LOW);
    (void)sd_nvic_ClearPendingIRQ(GPIOTE_IRQn);
    (void)sd_nvic_EnableIRQ(GPIOTE_IRQn);

    NRF_RTC1->TASKS_STOP = 1UL;
    NRF_RTC1->TASKS_CLEAR = 1UL;
    NRF_RTC1->PRESCALER = 31UL;
    NRF_RTC1->INTENCLR = 0xFFFFFFFFUL;
    NRF_RTC1->EVTENCLR = 0xFFFFFFFFUL;
    NRF_RTC1->EVENTS_COMPARE[0] = 0UL;
    NRF_RTC1->TASKS_START = 1UL;

    (void)sd_nvic_SetPriority(RTC1_IRQn, APP_IRQ_PRIORITY_LOW);
    (void)sd_nvic_ClearPendingIRQ(RTC1_IRQn);
    (void)sd_nvic_EnableIRQ(RTC1_IRQn);
#if BOARD_WK_PULSE
    s_pulse = false;
    s_sleep_req = false;
    s_soft_idle = false;
    s_alive = power_off_ticks();
#endif
}

uint32_t power_off_ticks(void) {
    return NRF_RTC1->COUNTER & 0x00FFFFFFUL;
}

void power_off_set_led(bool on) {
#if BOARD_NRF_LED
    if (on) {
        NRF_GPIO->OUTSET = (1UL << PIN_LED);
    } else {
        NRF_GPIO->OUTCLR = (1UL << PIN_LED);
    }
#else
    (void)on;
#endif
}

void power_off_schedule_wake(uint32_t ticks_ahead) {
    uint32_t pm = __get_PRIMASK();
    uint32_t at = 0UL;

    __disable_irq();
    if (wake_sched_request(&s_wake, power_off_ticks(), ticks_ahead, &at)) {
        hal_arm_wake_compare(at);
    }
    __set_PRIMASK(pm);
}

void power_off_cancel_wake(void) {
    uint32_t pm = __get_PRIMASK();

    __disable_irq();
    wake_sched_cancel(&s_wake);
    NRF_RTC1->INTENCLR = RTC_INTENCLR_COMPARE0_Msk;
    NRF_RTC1->EVENTS_COMPARE[0] = 0UL;
    __set_PRIMASK(pm);
}

static bool wk_pin_level(void) {
    return (NRF_GPIO->IN & (1UL << PIN_WK)) != 0UL;
}

#if BOARD_WK_PULSE
bool power_off_wk_is_high(void) {
    return !s_soft_idle;
}

static void pulse_leave_soft_idle(void) {
    if (s_soft_idle) {
        s_soft_idle = false;
        ble_hid_resume_from_abort();
    }
}

static void pulse_poll(void) {
    uint32_t pm = __get_PRIMASK();
    bool seen;

    __disable_irq();
    seen = s_pulse;
    s_pulse = false;
    __set_PRIMASK(pm);
    if (!seen) {
        return;
    }
    s_alive = power_off_ticks();
    s_sleep_req = false;
    pulse_leave_soft_idle();
}

bool power_off_pulse_on_cmd(const uart_cmd_t *cmd) {
    s_alive = power_off_ticks();
    pulse_leave_soft_idle();
    s_sleep_req = (cmd->type == (uint8_t)UART_MSG_SLEEP);
    return s_sleep_req;
}

bool power_off_commit_system_off(void) {
    if (s_pulse || wk_pin_level()) {
        power_off_abort_cleanup();
        s_pulse = true;
        pulse_poll();
        return false;
    }
    uart_proto_deinit();
    power_off_cancel_wake();
    NRF_RTC1->TASKS_STOP = 1UL;
    NRF_GPIOTE->INTENCLR = GPIOTE_INTENCLR_PORT_Msk;
    NRF_GPIO->PIN_CNF[PIN_WK] = (GPIO_PIN_CNF_SENSE_High << GPIO_PIN_CNF_SENSE_Pos);
    if (s_pulse || wk_pin_level() || NRF_GPIOTE->EVENTS_PORT != 0UL) {
        uart_proto_init();
        NRF_RTC1->TASKS_START = 1UL;
        hal_arm_wk_sense_low();
        NRF_GPIOTE->EVENTS_PORT = 0UL;
        NRF_GPIOTE->INTENSET = GPIOTE_INTENSET_PORT_Msk;
        s_pulse = true;
        pulse_poll();
        return false;
    }
#if defined(ENABLE_RF24) && ENABLE_RF24
    if (ble_hid_is_sd_enabled()) {
        (void)sd_power_system_off();
        (void)sd_nvic_SystemReset();
    } else {
        nrf51_hal_system_off();
    }
#else
    (void)sd_power_system_off();
    (void)sd_nvic_SystemReset();
#endif
    return true;
}

void power_off_abort_cleanup(void) {
    hal_arm_wk_sense_low();
}

void GPIOTE_IRQHandler(void) {
    if (NRF_GPIOTE->EVENTS_PORT != 0UL) {
        bool suspended = uart_proto_is_suspended();

        NRF_GPIOTE->EVENTS_PORT = 0UL;
        if (s_sleep_req || !suspended || wk_pin_level()) {
            s_pulse = true;
        }
        uart_proto_on_rx_sense();
        __SEV();
    }
}
#else
bool power_off_wk_is_high(void) {
    return wk_pin_level();
}

bool power_off_commit_system_off(void) {
    if (power_off_wk_is_high()) {
        power_off_abort_cleanup();
        return false;
    }
    power_off_set_led(false);
    uart_proto_deinit();
    power_off_cancel_wake();
    NRF_RTC1->TASKS_STOP = 1UL;
    NRF_GPIOTE->INTENCLR = GPIOTE_INTENCLR_PORT_Msk;
    NRF_GPIO->PIN_CNF[PIN_WK] = 0x00020004UL;
    NRF_GPIOTE->EVENTS_PORT = 0UL;
    (void)sd_nvic_ClearPendingIRQ(GPIOTE_IRQn);
    if (power_off_wk_is_high()) {
        uart_proto_init();
        NRF_RTC1->TASKS_START = 1UL;
        hal_arm_wk_sense_low();
        NRF_GPIOTE->EVENTS_PORT = 0UL;
        NRF_GPIOTE->INTENSET = GPIOTE_INTENSET_PORT_Msk;
        s_pwr_st.low_debouncing = false;
        s_pwr_st.sleep_aborts++;
        return false;
    }
#if defined(ENABLE_RF24) && ENABLE_RF24
    if (ble_hid_is_sd_enabled()) {
        (void)sd_power_system_off();
        (void)sd_nvic_SystemReset();
    } else {
        nrf51_hal_system_off();
    }
#else
    (void)sd_power_system_off();
    (void)sd_nvic_SystemReset();
#endif
    return true;
}

void power_off_abort_cleanup(void) {
    s_pwr_st.low_debouncing = false;
    s_pwr_st.sleep_aborts++;
    hal_arm_wk_sense_low();
}

void GPIOTE_IRQHandler(void) {
    if (NRF_GPIOTE->EVENTS_PORT != 0UL) {
        NRF_GPIOTE->EVENTS_PORT = 0UL;
        if (!power_off_wk_is_high()) {
            hal_disarm_wk_sense();
        }
        uart_proto_on_rx_sense();
        __SEV();
    }
}
#endif

void RTC1_IRQHandler(void) {
    if (NRF_RTC1->EVENTS_COMPARE[0] != 0UL) {
        NRF_RTC1->EVENTS_COMPARE[0] = 0UL;
        NRF_RTC1->INTENCLR = RTC_INTENCLR_COMPARE0_Msk;
        wake_sched_fired(&s_wake);
    }
    __SEV();
}

#else

static bool s_mock_wk_high = true;
static uint32_t s_mock_ticks = 0UL;
static uint32_t s_mock_sys_off_calls = 0UL;
static bool s_mock_led = false;

static void hal_arm_wk_sense_low(void) {
}

static void hal_disarm_wk_sense(void) {
}

void power_off_test_reset(void) {
    power_off_sm_reset(&s_pwr_st);
    wake_sched_cancel(&s_wake);
    s_mock_wk_high = true;
    s_mock_ticks = 0UL;
    s_mock_sys_off_calls = 0UL;
    s_mock_led = false;
}

void power_off_test_set_wk(bool high) {
    s_mock_wk_high = high;
}

void power_off_test_advance_ticks(uint32_t delta) {
    s_mock_ticks = (s_mock_ticks + delta) & 0x00FFFFFFUL;
}

uint32_t power_off_test_system_off_calls(void) {
    return s_mock_sys_off_calls;
}

bool power_off_test_led_state(void) {
    return s_mock_led;
}

const power_off_state_t *power_off_test_state(void) {
    return &s_pwr_st;
}

bool power_off_test_wake_armed_at(uint32_t *at) {
    if (at != 0) {
        *at = s_wake.at;
    }
    return s_wake.armed;
}

void power_off_test_fire_wake(void) {
    wake_sched_fired(&s_wake);
}

void power_off_init(void) {
    power_off_sm_reset(&s_pwr_st);
    wake_sched_cancel(&s_wake);
    s_mock_led = false;
}

uint32_t power_off_ticks(void) {
    return s_mock_ticks;
}

void power_off_set_led(bool on) {
#if BOARD_NRF_LED
    s_mock_led = on;
#else
    (void)on;
#endif
}

void power_off_schedule_wake(uint32_t ticks_ahead) {
    uint32_t at = 0UL;

    (void)wake_sched_request(&s_wake, s_mock_ticks, ticks_ahead, &at);
}

void power_off_cancel_wake(void) {
    wake_sched_cancel(&s_wake);
}

bool power_off_wk_is_high(void) {
    return s_mock_wk_high;
}

bool power_off_commit_system_off(void) {
    if (s_mock_wk_high) {
        power_off_abort_cleanup();
        return false;
    }
    s_mock_led = false;
    uart_proto_deinit();
    s_mock_sys_off_calls++;
    return true;
}

void power_off_abort_cleanup(void) {
    s_pwr_st.low_debouncing = false;
    s_pwr_st.sleep_aborts++;
}

void GPIOTE_IRQHandler(void) {
}

void RTC1_IRQHandler(void) {
}

#endif

#if BOARD_WK_PULSE && !defined(HOST_TEST)
bool power_off_should_sleep(bool uart_idle, bool flash_busy) {
    uint32_t since;

    pulse_poll();
    if (s_soft_idle) {
        return false;
    }
    if (s_sleep_req) {
        if (uart_idle && !flash_busy) {
            return true;
        }
        power_off_schedule_wake(5UL);
        return false;
    }
    since = (power_off_ticks() - s_alive) & 0x00FFFFFFUL;
    if (since >= POWER_OFF_FALLBACK_TICKS) {
        ble_hid_prepare_sleep();
        s_soft_idle = true;
        return false;
    }
    power_off_schedule_wake(POWER_OFF_FALLBACK_TICKS - since);
    return false;
}
#else
bool power_off_should_sleep(bool uart_idle, bool flash_busy) {
    uint32_t wake_ticks = 0UL;
    bool wk_high = power_off_wk_is_high();
    bool ready;

    if (!wk_high && !s_pwr_st.low_debouncing) {
        hal_disarm_wk_sense();
    } else if (wk_high && s_pwr_st.low_debouncing) {
        hal_arm_wk_sense_low();
    }
    ready = power_off_sm_step(
        &s_pwr_st,
        wk_high,
        power_off_ticks(),
        uart_idle,
        flash_busy,
        &wake_ticks
    );
    if (!ready && wake_ticks > 0UL) {
        power_off_schedule_wake(wake_ticks);
    }
    return ready;
}
#endif
