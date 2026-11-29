#ifndef HAL_UART_BLE_H
#define HAL_UART_BLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void uart_ble_init(uint32_t apb2_hz);
void uart_ble_set_pclk(uint32_t apb2_hz);
void uart_ble_set_clock_gate(bool enable);
void uart_ble_write(const uint8_t *buf, size_t len);
void uart_ble_flush_tx(void);

bool uart_ble_read_byte(uint8_t *out_byte);
uint32_t uart_ble_get_rx_total(void);
void uart_ble_get_last_rx(uint8_t out_bytes[16], uint8_t *out_count);

void wk_pin_init(void);
void wk_pin_set(bool high);
bool wk_pin_get(void);

#endif /* HAL_UART_BLE_H */
