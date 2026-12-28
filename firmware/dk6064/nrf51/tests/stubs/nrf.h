#ifndef TEST_STUB_NRF_H
#define TEST_STUB_NRF_H

#include <stdint.h>

#include "nrf51_bitfields.h"

typedef struct {
    uint32_t PIN_CNF[32];
    uint32_t IN;
    uint32_t OUTSET;
    uint32_t OUTCLR;
} stub_gpio_t;

typedef struct {
    uint32_t INTENSET;
    uint32_t INTENCLR;
    uint32_t EVENTS_PORT;
} stub_gpiote_t;

typedef struct {
    uint32_t TASKS_START;
    uint32_t TASKS_STOP;
    uint32_t TASKS_CLEAR;
    uint32_t PRESCALER;
    uint32_t COUNTER;
    uint32_t INTENSET;
    uint32_t INTENCLR;
    uint32_t EVTENCLR;
    uint32_t EVENTS_COMPARE[4];
    uint32_t CC[4];
} stub_rtc_t;

extern stub_gpio_t stub_gpio;
extern stub_gpiote_t stub_gpiote;
extern stub_rtc_t stub_rtc1;

#define NRF_GPIO (&stub_gpio)
#define NRF_GPIOTE (&stub_gpiote)
#define NRF_RTC1 (&stub_rtc1)

#define GPIOTE_IRQn 6
#define RTC1_IRQn 17

#define __get_PRIMASK() 0UL
#define __set_PRIMASK(x) ((void)(x))
#define __disable_irq() ((void)0)
#define __SEV() ((void)0)

#endif
