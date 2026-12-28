#ifndef HAL_UART_BLE_H
#define HAL_UART_BLE_H

#include <stdbool.h>
#include <stdint.h>

#define UART_BLE_BAUD         115200UL
#define UART_BLE_RX_RING_SIZE 64U
#define UART_BLE_TX_RING_SIZE 64U
#define UART_BLE_LAST_RX_MAX  16U
#define UART_BLE_WAKE_BYTE    0xFFU
#define UART_BLE_WAKE_IDLE_MS 10UL
#define UART_BLE_WAKE_SETTLE_MS 2UL
#define UART_BLE_WK_PULSE_MS 5UL
#define UART_BLE_SLEEP_GUARD_MS 2UL
#define UART_BLE_FRAME_START 0xFDU
#define UART_BLE_FRAME_END 0xFFU
#define UART_BLE_CMD_SLEEP 0x12U
#define UART_BLE_SLEEP_KEY0 0x5AU
#define UART_BLE_SLEEP_KEY1 0xA5U

uint32_t uart_ble_calc_brr(uint32_t apb2_hz);
void uart_ble_init(uint32_t apb2_hz);
void uart_ble_set_pclk(uint32_t apb2_hz);
void uart_ble_set_clock_gate(bool enable);
void uart_ble_request_wake(void);
void uart_ble_flush_tx(void);
bool uart_ble_tx_busy(void);
bool uart_ble_write(const uint8_t *buf, uint16_t len);
bool uart_ble_read_byte(uint8_t *out);
uint16_t uart_ble_rx_available(void);
uint32_t uart_ble_rx_total(void);
uint8_t uart_ble_get_last_rx(uint8_t out[UART_BLE_LAST_RX_MAX]);
void USART1_IRQHandler(void);

void wk_pin_init(void);
void wk_pin_set(bool high);
bool wk_pin_is_high(void);
void wk_pin_sleep_edge(uint32_t pulse_ms);

#ifdef HOST_TEST
void uart_ble_test_reset(void);
void uart_ble_test_inject_rx(const uint8_t *data, uint16_t len);
uint16_t uart_ble_test_take_tx(uint8_t *out, uint16_t cap);
uint32_t uart_ble_test_get_pclk(void);
bool uart_ble_test_is_gated(void);
void uart_ble_test_set_tx_busy(bool busy);
void uart_ble_test_set_tx_stall(bool stall);
uint32_t uart_ble_test_wake_count(void);
uint32_t uart_ble_test_last_flush_mhz(void);
uint32_t uart_ble_test_sleep_edge_count(void);
#endif

#endif
