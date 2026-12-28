#include "hal/uart_ble.h"
#include "board.h"
#include "hal/clock.h"
#include "hal/gpio.h"

#include <string.h>

static volatile uint8_t s_rx_ring[UART_BLE_RX_RING_SIZE];
static volatile uint16_t s_rx_head = 0U;
static volatile uint16_t s_rx_tail = 0U;
static volatile uint8_t s_last_rx[UART_BLE_LAST_RX_MAX];
static volatile uint8_t s_last_rx_len = 0U;
static volatile uint32_t s_rx_total = 0UL;
static uint32_t s_apb2_hz = 16000000UL;
static bool s_inited = false;
static bool s_clk_enabled = false;
static bool s_wk_high = false;
static bool s_wake_due = true;
static uint32_t s_last_tx_ms = 0UL;

static void push_rx_byte(uint8_t b) {
    uint16_t next = (uint16_t)((s_rx_head + 1U) % UART_BLE_RX_RING_SIZE);
    uint8_t i;

    if (next != s_rx_tail) {
        s_rx_ring[s_rx_head] = b;
        s_rx_head = next;
    }
    if (s_last_rx_len < UART_BLE_LAST_RX_MAX) {
        s_last_rx[s_last_rx_len] = b;
        s_last_rx_len++;
    } else {
        for (i = 0U; i < (UART_BLE_LAST_RX_MAX - 1U); ++i) {
            s_last_rx[i] = s_last_rx[i + 1U];
        }
        s_last_rx[UART_BLE_LAST_RX_MAX - 1U] = b;
    }
    s_rx_total++;
}

uint32_t uart_ble_calc_brr(uint32_t apb2_hz) {
    uint32_t hz = (apb2_hz != 0UL) ? apb2_hz : 16000000UL;
    return (hz + (UART_BLE_BAUD / 2UL)) / UART_BLE_BAUD;
}

#ifndef HOST_TEST
#include "stm32f4xx.h"

static volatile uint8_t s_tx_ring[UART_BLE_TX_RING_SIZE];
static volatile uint16_t s_tx_head = 0U;
static volatile uint16_t s_tx_tail = 0U;

static void hw_usart_apply_cfg(uint32_t brr) {
    USART1->CR1 = 0UL;
    USART1->BRR = brr;
    USART1->CR2 = 0UL;
    USART1->CR3 = 0UL;
    USART1->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_UE;
}

void uart_ble_init(uint32_t apb2_hz) {
    volatile uint32_t tmp;

    s_apb2_hz = (apb2_hz != 0UL) ? apb2_hz : 16000000UL;
    s_wake_due = true;
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_tx_head = 0U;
    s_tx_tail = 0U;
    s_last_rx_len = 0U;
    s_rx_total = 0UL;

    gpio_cfg(PIN_UART_TX, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_SPEED_FAST, 7U);
    gpio_cfg(PIN_UART_RX, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_SPEED_FAST, 7U);

    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    tmp = RCC->APB2ENR;
    (void)tmp;
    __DSB();

    hw_usart_apply_cfg(uart_ble_calc_brr(s_apb2_hz));
    NVIC_SetPriority(USART1_IRQn, 2UL);
    NVIC_ClearPendingIRQ(USART1_IRQn);
    NVIC_EnableIRQ(USART1_IRQn);
    s_clk_enabled = true;
    s_inited = true;
}

void uart_ble_set_pclk(uint32_t apb2_hz) {
    uint32_t pm;

    s_apb2_hz = (apb2_hz != 0UL) ? apb2_hz : 16000000UL;
    if (!s_inited || !s_clk_enabled) {
        return;
    }
    uart_ble_flush_tx();
    pm = __get_PRIMASK();
    __disable_irq();
    USART1->CR1 &= ~USART_CR1_UE;
    USART1->BRR = uart_ble_calc_brr(s_apb2_hz);
    USART1->CR1 |= USART_CR1_UE;
    __set_PRIMASK(pm);
    __ISB();
}

void uart_ble_set_clock_gate(bool enable) {
    volatile uint32_t tmp;

    if (!s_inited) {
        return;
    }
    if (enable) {
        if (!s_clk_enabled) {
            s_wake_due = true;
            RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
            tmp = RCC->APB2ENR;
            (void)tmp;
            __DSB();
            s_tx_head = 0U;
            s_tx_tail = 0U;
            gpio_cfg(PIN_UART_TX, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_SPEED_FAST, 7U);
            hw_usart_apply_cfg(uart_ble_calc_brr(s_apb2_hz));
            NVIC_ClearPendingIRQ(USART1_IRQn);
            NVIC_EnableIRQ(USART1_IRQn);
            s_clk_enabled = true;
        }
    } else if (s_clk_enabled) {
        uart_ble_flush_tx();
        s_wake_due = true;
        NVIC_DisableIRQ(USART1_IRQn);
        USART1->CR1 &= ~(USART_CR1_TXEIE | USART_CR1_RXNEIE | USART_CR1_UE);
        gpio_write(PIN_UART_TX, true);
        gpio_cfg(PIN_UART_TX, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        RCC->APB2ENR &= ~RCC_APB2ENR_USART1EN;
        tmp = RCC->APB2ENR;
        (void)tmp;
        s_clk_enabled = false;
    }
}

void uart_ble_flush_tx(void) {
    uint32_t tmout = 200000UL;

    if (!s_inited || !s_clk_enabled) {
        return;
    }
    while (s_tx_head != s_tx_tail && tmout > 0UL) {
        uint32_t pm = __get_PRIMASK();
        __disable_irq();
        if (s_tx_head != s_tx_tail && (USART1->SR & USART_SR_TXE) != 0UL) {
            USART1->DR = s_tx_ring[s_tx_tail];
            s_tx_tail = (uint16_t)((s_tx_tail + 1U) % UART_BLE_TX_RING_SIZE);
            if (s_tx_head == s_tx_tail) {
                USART1->CR1 &= ~USART_CR1_TXEIE;
            }
        }
        __set_PRIMASK(pm);
        tmout--;
    }
    tmout = 200000UL;
    while (((USART1->SR & USART_SR_TC) == 0UL) && tmout > 0UL) {
        tmout--;
    }
}

bool uart_ble_tx_busy(void) {
    uint32_t pm;
    bool busy;

    if (!s_inited || !s_clk_enabled) {
        return false;
    }
    pm = __get_PRIMASK();
    __disable_irq();
    busy = (s_tx_head != s_tx_tail) || ((USART1->SR & USART_SR_TC) == 0UL);
    __set_PRIMASK(pm);
    return busy;
}

static bool uart_ble_write_raw(const uint8_t *buf, uint16_t len) {
    uint32_t pm;
    uint16_t used;
    uint16_t free_slots;
    uint16_t i;
    uint32_t tmout = 200000UL;

    if (len == 0U) {
        return true;
    }
    if (buf == 0 || !s_inited || !s_clk_enabled || len > (UART_BLE_TX_RING_SIZE - 1U)) {
        return false;
    }
    pm = __get_PRIMASK();
    __disable_irq();
    used = (uint16_t)((s_tx_head + UART_BLE_TX_RING_SIZE - s_tx_tail) % UART_BLE_TX_RING_SIZE);
    free_slots = (uint16_t)((UART_BLE_TX_RING_SIZE - 1U) - used);
    while (len > free_slots && tmout > 0UL) {
        if (s_tx_head != s_tx_tail && (USART1->SR & USART_SR_TXE) != 0UL) {
            USART1->DR = s_tx_ring[s_tx_tail];
            s_tx_tail = (uint16_t)((s_tx_tail + 1U) % UART_BLE_TX_RING_SIZE);
        } else {
            USART1->CR1 |= USART_CR1_TXEIE;
            __set_PRIMASK(pm);
            __NOP();
            __disable_irq();
        }
        used = (uint16_t)((s_tx_head + UART_BLE_TX_RING_SIZE - s_tx_tail) % UART_BLE_TX_RING_SIZE);
        free_slots = (uint16_t)((UART_BLE_TX_RING_SIZE - 1U) - used);
        tmout--;
    }
    if (len > free_slots) {
        __set_PRIMASK(pm);
        return false;
    }
    for (i = 0U; i < len; ++i) {
        s_tx_ring[s_tx_head] = buf[i];
        s_tx_head = (uint16_t)((s_tx_head + 1U) % UART_BLE_TX_RING_SIZE);
    }
    USART1->CR1 |= USART_CR1_TXEIE;
    __set_PRIMASK(pm);
    __ISB();
    return true;
}

bool uart_ble_read_byte(uint8_t *out) {
    uint32_t pm;

    if (out == 0) {
        return false;
    }
    pm = __get_PRIMASK();
    __disable_irq();
    if (s_rx_head == s_rx_tail) {
        __set_PRIMASK(pm);
        return false;
    }
    *out = s_rx_ring[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1U) % UART_BLE_RX_RING_SIZE);
    __set_PRIMASK(pm);
    return true;
}

uint16_t uart_ble_rx_available(void) {
    uint32_t pm = __get_PRIMASK();
    uint16_t n;

    __disable_irq();
    n = (uint16_t)((s_rx_head + UART_BLE_RX_RING_SIZE - s_rx_tail) % UART_BLE_RX_RING_SIZE);
    __set_PRIMASK(pm);
    return n;
}

uint8_t uart_ble_get_last_rx(uint8_t out[UART_BLE_LAST_RX_MAX]) {
    uint32_t pm;
    uint8_t n;
    uint8_t i;

    if (out == 0) {
        return 0U;
    }
    pm = __get_PRIMASK();
    __disable_irq();
    n = s_last_rx_len;
    for (i = 0U; i < n; ++i) {
        out[i] = s_last_rx[i];
    }
    __set_PRIMASK(pm);
    return n;
}

void USART1_IRQHandler(void) {
    uint32_t sr = USART1->SR;

    if ((sr & (USART_SR_ORE | USART_SR_NE | USART_SR_FE | USART_SR_PE | USART_SR_RXNE)) != 0UL) {
        uint8_t dr = (uint8_t)(USART1->DR & 0xFFUL);
        if ((sr & USART_SR_RXNE) != 0UL && (sr & (USART_SR_FE | USART_SR_NE | USART_SR_PE)) == 0UL) {
            push_rx_byte(dr);
        }
    }
    if ((sr & USART_SR_TXE) != 0UL && (USART1->CR1 & USART_CR1_TXEIE) != 0UL) {
        if (s_tx_head != s_tx_tail) {
            USART1->DR = s_tx_ring[s_tx_tail];
            s_tx_tail = (uint16_t)((s_tx_tail + 1U) % UART_BLE_TX_RING_SIZE);
            if (s_tx_head == s_tx_tail) {
                USART1->CR1 &= ~USART_CR1_TXEIE;
            }
        } else {
            USART1->CR1 &= ~USART_CR1_TXEIE;
        }
    }
}

#else

#define UART_BLE_TEST_TX_CAP 512U

static uint8_t s_sim_tx_buf[UART_BLE_TEST_TX_CAP];
static uint16_t s_sim_tx_len = 0U;
static uint16_t s_sim_tx_ring_used = 0U;
static bool s_sim_tx_busy = false;
static bool s_sim_tx_stall = false;
static uint32_t s_sim_last_flush_mhz = 0UL;
static uint32_t s_sim_sleep_edge_count = 0UL;
static uint32_t s_sim_wake_count = 0UL;

void uart_ble_test_reset(void) {
    s_wake_due = true;
    s_last_tx_ms = 0UL;
    s_rx_head = 0U;
    s_rx_tail = 0U;
    memset((void *)s_last_rx, 0, sizeof(s_last_rx));
    s_last_rx_len = 0U;
    s_rx_total = 0UL;
    s_apb2_hz = 16000000UL;
    s_inited = false;
    s_clk_enabled = false;
    s_wk_high = false;
    s_sim_tx_len = 0U;
    s_sim_tx_ring_used = 0U;
    s_sim_tx_busy = false;
    s_sim_tx_stall = false;
    s_sim_last_flush_mhz = 0UL;
    s_sim_sleep_edge_count = 0UL;
    s_sim_wake_count = 0UL;
}

void uart_ble_test_inject_rx(const uint8_t *data, uint16_t len) {
    uint16_t i;

    if (data == 0) {
        return;
    }
    for (i = 0U; i < len; ++i) {
        push_rx_byte(data[i]);
    }
}

uint16_t uart_ble_test_take_tx(uint8_t *out, uint16_t cap) {
    uint16_t n = (s_sim_tx_len < cap) ? s_sim_tx_len : cap;

    if (out != 0 && n > 0U) {
        memcpy(out, s_sim_tx_buf, n);
    }
    if (n > 0U && n < s_sim_tx_len) {
        memmove(s_sim_tx_buf, &s_sim_tx_buf[n], (size_t)(s_sim_tx_len - n));
    }
    s_sim_tx_len = (uint16_t)(s_sim_tx_len - n);
    s_sim_tx_ring_used = 0U;
    return n;
}

uint32_t uart_ble_test_get_pclk(void) {
    return s_apb2_hz;
}

bool uart_ble_test_is_gated(void) {
    return s_inited && !s_clk_enabled;
}

void uart_ble_test_set_tx_busy(bool busy) {
    s_sim_tx_busy = busy;
}

void uart_ble_test_set_tx_stall(bool stall) {
    s_sim_tx_stall = stall;
}

uint32_t uart_ble_test_last_flush_mhz(void) {
    return s_sim_last_flush_mhz;
}

uint32_t uart_ble_test_sleep_edge_count(void) {
    return s_sim_sleep_edge_count;
}

uint32_t uart_ble_test_wake_count(void) {
    return s_sim_wake_count;
}

void uart_ble_init(uint32_t apb2_hz) {
    s_apb2_hz = (apb2_hz != 0UL) ? apb2_hz : 16000000UL;
    s_wake_due = true;
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_last_rx_len = 0U;
    s_rx_total = 0UL;
    s_sim_tx_len = 0U;
    s_sim_tx_ring_used = 0U;
    s_sim_tx_busy = false;
    gpio_cfg(PIN_UART_TX, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_SPEED_FAST, 7U);
    gpio_cfg(PIN_UART_RX, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_SPEED_FAST, 7U);
    s_clk_enabled = true;
    s_inited = true;
}

void uart_ble_set_pclk(uint32_t apb2_hz) {
    s_apb2_hz = (apb2_hz != 0UL) ? apb2_hz : 16000000UL;
    if (s_inited && s_clk_enabled) {
        s_sim_tx_busy = false;
        s_sim_tx_ring_used = 0U;
    }
}

void uart_ble_set_clock_gate(bool enable) {
    if (!s_inited) {
        return;
    }
    if (enable) {
        if (!s_clk_enabled) {
            s_wake_due = true;
            gpio_cfg(PIN_UART_TX, GPIO_MODE_AF, GPIO_PULL_UP, GPIO_SPEED_FAST, 7U);
            s_clk_enabled = true;
        }
    } else if (s_clk_enabled) {
        s_sim_tx_busy = false;
        s_sim_tx_ring_used = 0U;
        s_wake_due = true;
        gpio_write(PIN_UART_TX, true);
        gpio_cfg(PIN_UART_TX, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
        s_clk_enabled = false;
    }
}

void uart_ble_flush_tx(void) {
    if (s_inited && s_clk_enabled) {
        s_sim_last_flush_mhz = clock_sysclk_mhz();
        if (!s_sim_tx_stall) {
            s_sim_tx_busy = false;
            s_sim_tx_ring_used = 0U;
        }
    }
}

bool uart_ble_tx_busy(void) {
    return s_inited && s_clk_enabled && (s_sim_tx_busy || s_sim_tx_ring_used > 0U);
}

static bool uart_ble_write_raw(const uint8_t *buf, uint16_t len) {
    if (len == 0U) {
        return true;
    }
    if (buf == 0 || !s_inited || !s_clk_enabled || len > (UART_BLE_TX_RING_SIZE - 1U)) {
        return false;
    }
    if ((uint16_t)(s_sim_tx_ring_used + len) > (UART_BLE_TX_RING_SIZE - 1U)) {
        if (s_sim_tx_stall) {
            return false;
        }
        s_sim_tx_ring_used = 0U;
    }
    if ((uint16_t)(s_sim_tx_len + len) > UART_BLE_TEST_TX_CAP) {
        return false;
    }
    memcpy(&s_sim_tx_buf[s_sim_tx_len], buf, len);
    s_sim_tx_len = (uint16_t)(s_sim_tx_len + len);
    s_sim_tx_ring_used = (uint16_t)(s_sim_tx_ring_used + len);
    return true;
}

bool uart_ble_read_byte(uint8_t *out) {
    if (out == 0 || s_rx_head == s_rx_tail) {
        return false;
    }
    *out = s_rx_ring[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1U) % UART_BLE_RX_RING_SIZE);
    return true;
}

uint16_t uart_ble_rx_available(void) {
    return (uint16_t)((s_rx_head + UART_BLE_RX_RING_SIZE - s_rx_tail) % UART_BLE_RX_RING_SIZE);
}

uint8_t uart_ble_get_last_rx(uint8_t out[UART_BLE_LAST_RX_MAX]) {
    uint8_t n = s_last_rx_len;

    if (out == 0) {
        return 0U;
    }
    if (n > 0U) {
        memcpy(out, (const void *)s_last_rx, n);
    }
    return n;
}

void USART1_IRQHandler(void) {
}

#endif

uint32_t uart_ble_rx_total(void) {
    return s_rx_total;
}

void uart_ble_request_wake(void) {
    s_wake_due = true;
}

bool uart_ble_write(const uint8_t *buf, uint16_t len) {
    static const uint8_t wake = UART_BLE_WAKE_BYTE;

    if (len == 0U) {
        return true;
    }
    if (buf == 0 || !s_inited || !s_clk_enabled || len > (UART_BLE_TX_RING_SIZE - 1U)) {
        return false;
    }
    if (s_wake_due || (millis() - s_last_tx_ms) > UART_BLE_WAKE_IDLE_MS) {
        if (!uart_ble_write_raw(&wake, 1U)) {
            return false;
        }
        s_wake_due = false;
#ifdef HOST_TEST
        s_sim_wake_count++;
#endif
        uart_ble_flush_tx();
        delay_ms(UART_BLE_WAKE_SETTLE_MS);
    }
    if (!uart_ble_write_raw(buf, len)) {
        return false;
    }
    s_last_tx_ms = millis();
    return true;
}

void wk_pin_init(void) {
    gpio_cfg(PIN_WK_PIN, GPIO_MODE_OUT, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    wk_pin_set(false);
}

void wk_pin_set(bool high) {
#if BOARD_WK_PULSE
    if (high) {
        gpio_write(PIN_WK_PIN, true);
        delay_ms(UART_BLE_WK_PULSE_MS);
    }
    s_wk_high = high;
    gpio_write(PIN_WK_PIN, false);
#else
    s_wk_high = high;
    gpio_write(PIN_WK_PIN, high);
#endif
}

bool wk_pin_is_high(void) {
    return s_wk_high;
}

void wk_pin_sleep_edge(uint32_t pulse_ms) {
#if BOARD_WK_PULSE
    static const uint8_t sleep_frame[5] = {
        UART_BLE_FRAME_START, UART_BLE_CMD_SLEEP, UART_BLE_SLEEP_KEY0, UART_BLE_SLEEP_KEY1, UART_BLE_FRAME_END
    };

    (void)pulse_ms;
    uart_ble_flush_tx();
    (void)uart_ble_write(sleep_frame, (uint16_t)sizeof(sleep_frame));
    uart_ble_flush_tx();
    delay_ms(UART_BLE_SLEEP_GUARD_MS);
    gpio_write(PIN_WK_PIN, false);
    s_wk_high = false;
#else
    uart_ble_flush_tx();
    if (!s_wk_high) {
        wk_pin_set(true);
        delay_ms((pulse_ms != 0UL) ? pulse_ms : 50UL);
    }
    wk_pin_set(false);
#endif
#ifdef HOST_TEST
    s_sim_sleep_edge_count++;
#endif
}
