#ifndef HAL_CLOCK_H
#define HAL_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

void clock_init_hsi_16mhz(void);
bool clock_enter_usb_48mhz(void);
void clock_enter_ble_16mhz(void);

uint32_t clock_get_sysclk_hz(void);
uint32_t clock_get_apb2_hz(void);
bool clock_is_usb_pll_active(void);

void clock_systick_enable(bool enable);
uint32_t millis(void);
void delay_ms(uint32_t ms);
void delay_us(uint32_t us);

#endif /* HAL_CLOCK_H */
