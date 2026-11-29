#include "hal/uart_ble.h"
#include "board_mtkb60ble.h"
#include "hal/gpio.h"
#include "stm32f4xx.h"

#define UART_RX_RING_SIZE 64U /* power of 2 */

static volatile uint8_t s_rx_ring[UART_RX_RING_SIZE];
static volatile uint8_t s_rx_head = 0U;
static volatile uint8_t s_rx_tail = 0U;
static volatile uint32_t s_rx_total = 0U;
static volatile uint8_t s_last_rx[16];
static volatile uint8_t s_last_rx_cnt = 0U;
static bool s_wk_high = false;
static bool s_inited = false;

void USART1_IRQHandler(void) {
    uint32_t sr = USART1->SR;
    if (sr & (USART_SR_ORE | USART_SR_NE | USART_SR_FE | USART_SR_PE)) {
        (void)USART1->DR; /* clear error flags */
    }
    if (sr & USART_SR_RXNE) {
        uint8_t b = (uint8_t)(USART1->DR & 0xFFU);
        uint8_t next = (uint8_t)((s_rx_head + 1U) & (UART_RX_RING_SIZE - 1U));
        if (next != s_rx_tail) {
            s_rx_ring[s_rx_head] = b;
            s_rx_head = next;
        }
        /* Rolling last-16 capture for diagnostics */
        if (s_last_rx_cnt < 16U) {
            s_last_rx[s_last_rx_cnt++] = b;
        } else {
            for (uint32_t i = 0; i < 15U; i++) {
                s_last_rx[i] = s_last_rx[i + 1U];
            }
            s_last_rx[15] = b;
        }
        s_rx_total++;
    }
}

void uart_ble_set_pclk(uint32_t apb2_hz) {
    if (!s_inited) return;
    uint32_t cr1 = USART1->CR1;
    USART1->CR1 = cr1 & ~USART_CR1_UE;
    USART1->BRR = (apb2_hz + (MTKB60BLE_UART_BAUD / 2U)) / MTKB60BLE_UART_BAUD;
    USART1->CR1 = cr1;
}

void uart_ble_init(uint32_t apb2_hz) {
    /* PA9 = TX (AF7 PP), PA10 = RX (AF7 PU) */
    gpio_cfg(PIN_UART_TX, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_SPEED_FAST, 7U);
    gpio_cfg(PIN_UART_RX, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_SPEED_FAST, 7U);

    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    (void)RCC->APB2ENR;

    USART1->CR1 = 0U;
    USART1->CR2 = 0U;
    USART1->CR3 = 0U;
    USART1->BRR = (apb2_hz + (MTKB60BLE_UART_BAUD / 2U)) / MTKB60BLE_UART_BAUD;
    USART1->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_UE;

    NVIC_SetPriority(USART1_IRQn, 2U);
    NVIC_EnableIRQ(USART1_IRQn);
    s_inited = true;
}

void uart_ble_set_clock_gate(bool enable) {
    if (enable) {
        RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
        (void)RCC->APB2ENR;
        USART1->CR1 |= USART_CR1_UE;
    } else {
        uart_ble_flush_tx();
        USART1->CR1 &= ~USART_CR1_UE;
        RCC->APB2ENR &= ~RCC_APB2ENR_USART1EN;
    }
}

void uart_ble_write(const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        uint32_t guard = 200000U;
        while ((USART1->SR & USART_SR_TXE) == 0U && --guard > 0U) {}
        USART1->DR = buf[i];
    }
    uart_ble_flush_tx();
}

void uart_ble_flush_tx(void) {
    if (!s_inited || (RCC->APB2ENR & RCC_APB2ENR_USART1EN) == 0U) return;
    if ((USART1->CR1 & USART_CR1_UE) == 0U) return;
    uint32_t guard = 200000U;
    while ((USART1->SR & USART_SR_TC) == 0U && --guard > 0U) {}
}

bool uart_ble_read_byte(uint8_t *out_byte) {
    if (s_rx_head == s_rx_tail) return false;
    *out_byte = s_rx_ring[s_rx_tail];
    s_rx_tail = (uint8_t)((s_rx_tail + 1U) & (UART_RX_RING_SIZE - 1U));
    return true;
}

uint32_t uart_ble_get_rx_total(void) {
    return s_rx_total;
}

void uart_ble_get_last_rx(uint8_t out_bytes[16], uint8_t *out_count) {
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uint8_t n = s_last_rx_cnt;
    for (uint8_t i = 0; i < n; i++) {
        out_bytes[i] = s_last_rx[i];
    }
    if (primask == 0U) {
        __enable_irq();
    }
    *out_count = n;
}

void wk_pin_init(void) {
    /* PA15 defaults to JTDI AF0 after reset; GPIO_MODE_OUT overrides JTAG JTDI while keeping PA13/14 SWD */
    gpio_cfg(PIN_BLE_WK, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    wk_pin_set(false);
}

void wk_pin_set(bool high) {
    s_wk_high = high;
    gpio_write(PIN_BLE_WK, high);
}

bool wk_pin_get(void) {
    return s_wk_high;
}
