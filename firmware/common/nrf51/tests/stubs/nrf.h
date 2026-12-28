#ifndef TEST_STUB_NRF_H
#define TEST_STUB_NRF_H

#include <stdint.h>

typedef enum {
    POWER_CLOCK_IRQn = 0,
    RADIO_IRQn = 1,
    UART0_IRQn = 2,
    GPIOTE_IRQn = 6,
    TIMER0_IRQn = 8,
    TIMER1_IRQn = 9,
    TIMER2_IRQn = 10,
    RTC0_IRQn = 11,
    TEMP_IRQn = 12,
    RNG_IRQn = 13,
    ECB_IRQn = 14,
    CCM_AAR_IRQn = 15,
    RTC1_IRQn = 17,
    SWI2_IRQn = 22,
    SWI4_IRQn = 24,
    SWI5_IRQn = 25
} IRQn_Type;

typedef struct {
    uint32_t GPREGRET;
} stub_power_t;

typedef struct {
    uint32_t TASKS_HFCLKSTOP;
    uint32_t TASKS_CTSTOP;
    uint32_t INTENCLR;
} stub_clock_t;

typedef struct {
    uint32_t SHORTS;
    uint32_t STATE;
    uint32_t EVENTS_DISABLED;
    uint32_t TASKS_DISABLE;
    uint32_t POWER;
} stub_radio_t;

typedef struct {
    uint32_t TASKS_STOP;
    uint32_t TASKS_SHUTDOWN;
} stub_timer_t;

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

typedef struct {
    uint32_t DEVICEID[2];
} stub_ficr_t;

extern stub_power_t stub_power;
extern stub_clock_t stub_clock;
extern stub_radio_t stub_radio;
extern stub_timer_t stub_timer2;
extern stub_rtc_t stub_rtc1;
extern stub_ficr_t stub_ficr;

#define NRF_POWER (&stub_power)
#define NRF_CLOCK (&stub_clock)
#define NRF_RADIO (&stub_radio)
#define NRF_TIMER2 (&stub_timer2)
#define NRF_RTC1 (&stub_rtc1)
#define NRF_FICR (&stub_ficr)

void NVIC_DisableIRQ(IRQn_Type irq);
void NVIC_ClearPendingIRQ(IRQn_Type irq);
void NVIC_SetPriority(IRQn_Type irq, uint32_t priority);
void NVIC_EnableIRQ(IRQn_Type irq);
void NVIC_SystemReset(void);

#endif
