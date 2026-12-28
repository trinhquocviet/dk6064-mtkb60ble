#ifndef HAL_CLOCK_H
#define HAL_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

void clock_init_hsi_16mhz(void);
bool clock_enter_usb_48mhz(void);
void clock_enter_ble_16mhz(void);
void clock_systick_enable(bool enable);
uint32_t clock_sysclk_mhz(void);
bool clock_is_vos_scale3(void);
uint32_t millis(void);
void clock_advance_millis(uint32_t delta_ms);
void delay_ms(uint32_t ms);
void delay_us(uint32_t us);
bool clock_deadline_due(bool pending, uint32_t at_ms, uint32_t now_ms);
void SysTick_Handler(void);

#ifdef HOST_TEST
void clock_test_set_millis(uint32_t now_ms);
void clock_test_advance_ms(uint32_t delta_ms);
void clock_test_set_usb_fail(bool fail);
#endif

#endif
