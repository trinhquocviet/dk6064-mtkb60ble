#include "uart_proto.h"
#include "ble_hid.h"
#include "board_nrf51.h"
#include "policy.h"
#include "power_off.h"
#include "radio_image.h"

#include <string.h>

static volatile uint8_t s_rx_ring[UART_RX_RING_SIZE];
static volatile uint16_t s_rx_head = 0U;
static volatile uint16_t s_rx_tail = 0U;
static volatile bool s_tx_active = false;
static volatile bool s_suspended = false;
static volatile uint32_t s_last_activity = 0UL;
static volatile uint32_t s_overruns = 0UL;
static bool s_inited = false;
static uart_parser_t s_parser;

static void resume_now(uint32_t now);

static uint8_t cmd_expected_len(uint8_t cmd) {
    switch (cmd) {
        case UART_CMD_KEYBOARD:
        case UART_CMD_UNPAIR:
#if defined(ENABLE_RF24) && ENABLE_RF24
        case UART_CMD_RF_24G:
#endif
        case UART_CMD_CH1:
        case UART_CMD_CH2:
        case UART_CMD_CH3:
        case UART_CMD_PAIR:
            return 11U;
        case UART_CMD_CONSUMER:
        case UART_CMD_SYSTEM:
        case UART_CMD_BATTERY:
        case UART_CMD_QUERY_MODE:
        case UART_CMD_RADIO_UPDATE:
        case UART_CMD_IDLE_MODE:
#if BOARD_WK_PULSE
        case UART_CMD_SLEEP:
#endif
            return 5U;
        case UART_CMD_BLE_NAME:
            return UART_NAME_FRAME_LEN;
        default:
            return 0U;
    }
}

static bool name_bytes_valid(const uint8_t name[BLE_NAME_MAX]) {
    bool ended = false;
    uint8_t i;

    for (i = 0U; i < BLE_NAME_MAX; ++i) {
        if (name[i] == 0U) {
            ended = true;
        } else if (ended || name[i] < 0x20U || name[i] == 0x7FU || name[i] > 0xF4U) {
            return false;
        }
    }
    return true;
}

static bool decode_frame(const uint8_t *buf, uart_cmd_t *out) {
    uint8_t cmd = buf[1];

    memset(out, 0, sizeof(*out));
    switch (cmd) {
        case UART_CMD_KEYBOARD:
            out->type = (uint8_t)UART_MSG_KEYBOARD;
            out->mods = buf[2];
            memcpy(out->keys, &buf[4], 6U);
            return true;
        case UART_CMD_UNPAIR:
            out->type = (uint8_t)UART_MSG_UNPAIR;
            return true;
        case UART_CMD_CH1:
        case UART_CMD_CH2:
        case UART_CMD_CH3:
            out->type = (uint8_t)UART_MSG_SET_CH;
            out->channel = (uint8_t)(cmd - UART_CMD_CH1);
            return true;
        case UART_CMD_CONSUMER:
            out->type = (uint8_t)UART_MSG_CONSUMER;
            out->usage16 = (uint16_t)buf[2] | ((uint16_t)buf[3] << 8U);
            return true;
        case UART_CMD_SYSTEM:
            out->type = (uint8_t)UART_MSG_SYSTEM;
            out->usage16 = (uint16_t)buf[2] | ((uint16_t)buf[3] << 8U);
            return true;
        case UART_CMD_BATTERY:
            out->type = (uint8_t)UART_MSG_BATTERY;
            out->battery_pct = (buf[2] > 100U) ? 100U : buf[2];
            return true;
        case UART_CMD_QUERY_MODE:
            out->type = (uint8_t)UART_MSG_QUERY_MODE;
            return true;
        case UART_CMD_PAIR:
            out->type = (uint8_t)UART_MSG_PAIR;
            return true;
        case UART_CMD_BLE_NAME:
            if (buf[2] > UART_NAME_OP_SET || !name_bytes_valid(&buf[3])) {
                return false;
            }
            out->type = (uint8_t)UART_MSG_BLE_NAME;
            out->name_set = (buf[2] == UART_NAME_OP_SET);
            memcpy(out->name, &buf[3], BLE_NAME_MAX);
            return true;
        case UART_CMD_RADIO_UPDATE:
            if (buf[2] > RADIO_OP_CONFIRM || buf[3] != (buf[2] ^ RADIO_OP_KEY)) {
                return false;
            }
            out->type = (uint8_t)UART_MSG_RADIO_UPDATE;
            out->radio_op = buf[2];
            return true;
        case UART_CMD_IDLE_MODE:
            if (buf[2] > 1U || buf[3] != (buf[2] ^ UART_IDLE_KEY)) {
                return false;
            }
            out->type = (uint8_t)UART_MSG_IDLE_MODE;
            out->idle_relaxed = (buf[2] != 0U);
            return true;
#if defined(ENABLE_RF24) && ENABLE_RF24
        case UART_CMD_RF_24G:
            out->type = (uint8_t)UART_MSG_RF_24G;
            return true;
#endif
#if BOARD_WK_PULSE
        case UART_CMD_SLEEP:
            if (buf[2] != UART_SLEEP_KEY0 || buf[3] != UART_SLEEP_KEY1) {
                return false;
            }
            out->type = (uint8_t)UART_MSG_SLEEP;
            return true;
#endif
        default:
            return false;
    }
}

void uart_proto_parser_init(uart_parser_t *p) {
    if (p == 0) {
        return;
    }
    memset(p, 0, sizeof(*p));
}

bool uart_proto_parser_feed_tick(uart_parser_t *p, uint8_t byte, uint32_t now_ticks, uart_cmd_t *out) {
    if (p == 0 || out == 0) {
        return false;
    }
    if (p->len == 0U) {
        if (byte == UART_FRAME_START) {
            p->buf[0] = UART_FRAME_START;
            p->len = 1U;
            p->expected_len = 0U;
            p->last_rx_tick = now_ticks;
        }
        return false;
    }
    p->last_rx_tick = now_ticks;
    if (byte == UART_FRAME_START) {
        p->buf[0] = UART_FRAME_START;
        p->len = 1U;
        p->expected_len = 0U;
        p->resyncs++;
        return false;
    }
    if (p->len == 1U) {
        uint8_t exp = cmd_expected_len(byte);
        if (exp == 0U) {
            if (byte == UART_CMD_FORBIDDEN_DFU) {
                p->dfu_rejected++;
            } else {
                p->ignored_cmds++;
            }
            p->len = 0U;
            p->expected_len = 0U;
            return false;
        }
        p->buf[1] = byte;
        p->len = 2U;
        p->expected_len = exp;
        return false;
    }
    p->buf[p->len] = byte;
    p->len++;
    if (p->len < p->expected_len) {
        return false;
    }
    p->len = 0U;
    if (p->buf[p->expected_len - 1U] != UART_FRAME_END) {
        p->expected_len = 0U;
        p->bad_frames++;
        return false;
    }
    p->expected_len = 0U;
    if (decode_frame(p->buf, out)) {
        p->ok_frames++;
        return true;
    }
    p->bad_frames++;
    return false;
}

bool uart_proto_parser_feed(uart_parser_t *p, uint8_t byte, uart_cmd_t *out) {
    return uart_proto_parser_feed_tick(p, byte, (p != 0) ? p->last_rx_tick : 0UL, out);
}

bool uart_proto_parser_expire(uart_parser_t *p, uint32_t now_ticks) {
    if (p == 0 || p->len == 0U) {
        return false;
    }
    if (policy_ticks_since(now_ticks, p->last_rx_tick) >= UART_PARSER_STALE_TICKS) {
        p->len = 0U;
        p->expected_len = 0U;
        p->bad_frames++;
        return true;
    }
    return false;
}

bool uart_proto_parser_is_idle(const uart_parser_t *p) {
    return (p == 0) || (p->len == 0U);
}

static void note_activity(void) {
    s_last_activity = power_off_ticks();
}

static void push_rx_byte(uint8_t b) {
    uint16_t next = (uint16_t)((s_rx_head + 1U) % UART_RX_RING_SIZE);
    if (next != s_rx_tail) {
        s_rx_ring[s_rx_head] = b;
        s_rx_head = next;
    }
    note_activity();
}

#ifndef HOST_TEST
#include "nrf.h"
#include "nrf_nvic.h"

static volatile uint8_t s_tx_ring[UART_TX_RING_SIZE];
static volatile uint16_t s_tx_head = 0U;
static volatile uint16_t s_tx_tail = 0U;

typedef struct {
    bool use_sd;
    uint8_t nested;
    uint32_t pm;
} uart_crit_t;

static void uart_crit_enter(uart_crit_t *c) {
    c->use_sd = ble_hid_is_sd_enabled();
    if (c->use_sd) {
        c->nested = 0U;
        (void)sd_nvic_critical_region_enter(&c->nested);
    } else {
        c->pm = __get_PRIMASK();
        __disable_irq();
    }
}

static void uart_crit_exit(const uart_crit_t *c) {
    if (c->use_sd) {
        (void)sd_nvic_critical_region_exit(c->nested);
    } else {
        __set_PRIMASK(c->pm);
    }
}

static bool rx_line_low(void) {
    return (NRF_GPIO->IN & (1UL << PIN_UART_RX)) == 0UL;
}

static void hal_suspend_pins(void) {
    NRF_UART0->INTENCLR = 0xFFFFFFFFUL;
    NRF_UART0->TASKS_STOPRX = 1UL;
    NRF_UART0->TASKS_STOPTX = 1UL;
    NRF_UART0->ENABLE = UART_ENABLE_ENABLE_Disabled;
    NRF_UART0->PSELTXD = 0xFFFFFFFFUL;
    NRF_UART0->PSELRXD = 0xFFFFFFFFUL;
    NRF_GPIO->OUTSET = (1UL << PIN_UART_TX);
    NRF_GPIO->PIN_CNF[PIN_UART_TX] =
        (GPIO_PIN_CNF_DIR_Output << GPIO_PIN_CNF_DIR_Pos) |
        (GPIO_PIN_CNF_INPUT_Disconnect << GPIO_PIN_CNF_INPUT_Pos);
    NRF_GPIO->PIN_CNF[PIN_UART_RX] =
        (GPIO_PIN_CNF_DIR_Input << GPIO_PIN_CNF_DIR_Pos) |
        (GPIO_PIN_CNF_INPUT_Connect << GPIO_PIN_CNF_INPUT_Pos) |
        (GPIO_PIN_CNF_PULL_Disabled << GPIO_PIN_CNF_PULL_Pos) |
        (GPIO_PIN_CNF_SENSE_Low << GPIO_PIN_CNF_SENSE_Pos);
}

static void hal_resume_pins(void) {
    NRF_GPIO->PIN_CNF[PIN_UART_RX] =
        (GPIO_PIN_CNF_DIR_Input << GPIO_PIN_CNF_DIR_Pos) |
        (GPIO_PIN_CNF_INPUT_Connect << GPIO_PIN_CNF_INPUT_Pos) |
        (GPIO_PIN_CNF_PULL_Disabled << GPIO_PIN_CNF_PULL_Pos) |
        (GPIO_PIN_CNF_SENSE_Disabled << GPIO_PIN_CNF_SENSE_Pos);
    NRF_UART0->PSELTXD = PIN_UART_TX;
    NRF_UART0->PSELRXD = PIN_UART_RX;
    NRF_UART0->EVENTS_RXDRDY = 0UL;
    NRF_UART0->EVENTS_TXDRDY = 0UL;
    NRF_UART0->EVENTS_ERROR = 0UL;
    NRF_UART0->ERRORSRC = 0x0FUL;
    NRF_UART0->ENABLE = UART_ENABLE_ENABLE_Enabled;
    NRF_UART0->INTENSET = UART_INTENSET_RXDRDY_Msk | UART_INTENSET_ERROR_Msk;
    NRF_UART0->TASKS_STARTRX = 1UL;
}

static bool pop_rx_byte(uint8_t *out) {
    uart_crit_t crit;
    bool ok = false;

    uart_crit_enter(&crit);
    if (s_rx_head != s_rx_tail) {
        *out = s_rx_ring[s_rx_tail];
        s_rx_tail = (uint16_t)((s_rx_tail + 1U) % UART_RX_RING_SIZE);
        ok = true;
    }
    uart_crit_exit(&crit);
    return ok;
}

void uart_proto_init(void) {
    if (s_inited) {
        return;
    }
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_tx_head = 0U;
    s_tx_tail = 0U;
    s_tx_active = false;
    s_suspended = false;
    uart_proto_parser_init(&s_parser);
    note_activity();

    NRF_GPIO->OUTSET = (1UL << PIN_UART_TX);
    NRF_GPIO->PIN_CNF[PIN_UART_TX] =
        (GPIO_PIN_CNF_DIR_Output << GPIO_PIN_CNF_DIR_Pos) |
        (GPIO_PIN_CNF_INPUT_Disconnect << GPIO_PIN_CNF_INPUT_Pos);
    NRF_GPIO->PIN_CNF[PIN_UART_RX] =
        (GPIO_PIN_CNF_DIR_Input << GPIO_PIN_CNF_DIR_Pos) |
        (GPIO_PIN_CNF_INPUT_Connect << GPIO_PIN_CNF_INPUT_Pos) |
        (GPIO_PIN_CNF_PULL_Disabled << GPIO_PIN_CNF_PULL_Pos);

    NRF_UART0->ENABLE = UART_ENABLE_ENABLE_Disabled;
    NRF_UART0->PSELTXD = PIN_UART_TX;
    NRF_UART0->PSELRXD = PIN_UART_RX;
    NRF_UART0->PSELRTS = 0xFFFFFFFFUL;
    NRF_UART0->PSELCTS = 0xFFFFFFFFUL;
    NRF_UART0->CONFIG = 0UL;
    NRF_UART0->BAUDRATE = UART_BAUDRATE_BAUDRATE_Baud115200;
    NRF_UART0->EVENTS_RXDRDY = 0UL;
    NRF_UART0->EVENTS_TXDRDY = 0UL;
    NRF_UART0->EVENTS_ERROR = 0UL;
    NRF_UART0->ERRORSRC = 0x0FUL;
    NRF_UART0->ENABLE = UART_ENABLE_ENABLE_Enabled;
    NRF_UART0->INTENCLR = 0xFFFFFFFFUL;
    NRF_UART0->INTENSET = UART_INTENSET_RXDRDY_Msk | UART_INTENSET_ERROR_Msk;

    (void)sd_nvic_SetPriority(UART0_IRQn, APP_IRQ_PRIORITY_UART);
    (void)sd_nvic_ClearPendingIRQ(UART0_IRQn);
    (void)sd_nvic_EnableIRQ(UART0_IRQn);

    NRF_UART0->TASKS_STARTRX = 1UL;
    s_inited = true;
}

void uart_proto_deinit(void) {
    uint32_t spin = 60000UL;

    if (!s_inited) {
        return;
    }
    while (s_tx_active && spin > 0UL) {
        spin--;
    }
    (void)sd_nvic_DisableIRQ(UART0_IRQn);
    NRF_UART0->INTENCLR = 0xFFFFFFFFUL;
    NRF_UART0->TASKS_STOPRX = 1UL;
    NRF_UART0->TASKS_STOPTX = 1UL;
    NRF_UART0->ENABLE = UART_ENABLE_ENABLE_Disabled;
    NRF_UART0->PSELTXD = 0xFFFFFFFFUL;
    NRF_UART0->PSELRXD = 0xFFFFFFFFUL;
    NRF_GPIO->PIN_CNF[PIN_UART_TX] = 0x00000002UL;
    NRF_GPIO->PIN_CNF[PIN_UART_RX] = 0x00000002UL;
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_tx_head = 0U;
    s_tx_tail = 0U;
    s_tx_active = false;
    s_suspended = false;
    uart_proto_parser_init(&s_parser);
    s_inited = false;
}

bool uart_proto_write(const uint8_t *data, uint16_t len) {
    uart_crit_t crit;
    uint16_t used;
    uint16_t free_slots;
    uint16_t i;

    if (len == 0U) {
        return true;
    }
    if (data == 0 || !s_inited || len > (UART_TX_RING_SIZE - 1U)) {
        return false;
    }
    uart_crit_enter(&crit);
    if (s_suspended) {
        resume_now(power_off_ticks());
    }
    used = (uint16_t)((s_tx_head + UART_TX_RING_SIZE - s_tx_tail) % UART_TX_RING_SIZE);
    free_slots = (uint16_t)((UART_TX_RING_SIZE - 1U) - used);
    if (len > free_slots) {
        uart_crit_exit(&crit);
        return false;
    }
    for (i = 0U; i < len; ++i) {
        s_tx_ring[s_tx_head] = data[i];
        s_tx_head = (uint16_t)((s_tx_head + 1U) % UART_TX_RING_SIZE);
    }
    note_activity();
    if (!s_tx_active && s_tx_head != s_tx_tail) {
        uint8_t first = s_tx_ring[s_tx_tail];
        s_tx_tail = (uint16_t)((s_tx_tail + 1U) % UART_TX_RING_SIZE);
        s_tx_active = true;
        NRF_UART0->EVENTS_TXDRDY = 0UL;
        NRF_UART0->INTENSET = UART_INTENSET_TXDRDY_Msk;
        NRF_UART0->TASKS_STARTTX = 1UL;
        NRF_UART0->TXD = first;
    }
    uart_crit_exit(&crit);
    return true;
}

void UART0_IRQHandler(void) {
    if (NRF_UART0->EVENTS_ERROR != 0UL) {
        uint32_t es = NRF_UART0->ERRORSRC;

        NRF_UART0->EVENTS_ERROR = 0UL;
        if ((es & UART_ERRORSRC_OVERRUN_Msk) != 0UL) {
            s_overruns++;
        }
        NRF_UART0->ERRORSRC = es;
    }
    while (NRF_UART0->EVENTS_RXDRDY != 0UL) {
        NRF_UART0->EVENTS_RXDRDY = 0UL;
        push_rx_byte((uint8_t)(NRF_UART0->RXD & 0xFFUL));
        __SEV();
    }
    if (NRF_UART0->EVENTS_TXDRDY != 0UL) {
        NRF_UART0->EVENTS_TXDRDY = 0UL;
        if (s_tx_head != s_tx_tail) {
            uint8_t next = s_tx_ring[s_tx_tail];
            s_tx_tail = (uint16_t)((s_tx_tail + 1U) % UART_TX_RING_SIZE);
            NRF_UART0->TXD = next;
        } else {
            NRF_UART0->INTENCLR = UART_INTENCLR_TXDRDY_Msk;
            NRF_UART0->TASKS_STOPTX = 1UL;
            s_tx_active = false;
        }
    }
}

#else

#define UART_TEST_TX_CAP 256U

typedef struct {
    uint8_t unused;
} uart_crit_t;

static uint8_t s_sim_tx[UART_TEST_TX_CAP];
static uint16_t s_sim_tx_len = 0U;
static bool s_sim_rx_low = false;

static void uart_crit_enter(uart_crit_t *c) {
    c->unused = 0U;
}

static void uart_crit_exit(const uart_crit_t *c) {
    (void)c;
}

static bool rx_line_low(void) {
    return s_sim_rx_low;
}

static void hal_suspend_pins(void) {
}

static void hal_resume_pins(void) {
}

static bool pop_rx_byte(uint8_t *out) {
    if (s_rx_head == s_rx_tail) {
        return false;
    }
    *out = s_rx_ring[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1U) % UART_RX_RING_SIZE);
    return true;
}

void uart_proto_test_reset(void) {
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_tx_active = false;
    s_inited = false;
    s_suspended = false;
    s_sim_rx_low = false;
    s_overruns = 0UL;
    s_last_activity = 0UL;
    s_sim_tx_len = 0U;
    memset(s_sim_tx, 0, sizeof(s_sim_tx));
    uart_proto_parser_init(&s_parser);
}

void uart_proto_test_inject_rx(const uint8_t *data, uint16_t len) {
    uint16_t i;

    if (data == 0) {
        return;
    }
    for (i = 0U; i < len; ++i) {
        push_rx_byte(data[i]);
    }
}

uint16_t uart_proto_test_take_tx(uint8_t *out, uint16_t cap) {
    uint16_t n = (s_sim_tx_len < cap) ? s_sim_tx_len : cap;

    if (out != 0 && n > 0U) {
        memcpy(out, s_sim_tx, n);
    }
    if (n > 0U && n < s_sim_tx_len) {
        memmove(s_sim_tx, &s_sim_tx[n], (size_t)(s_sim_tx_len - n));
    }
    s_sim_tx_len = (uint16_t)(s_sim_tx_len - n);
    return n;
}

bool uart_proto_test_is_hw_enabled(void) {
    return s_inited;
}

const uart_parser_t *uart_proto_test_parser(void) {
    return &s_parser;
}

void uart_proto_test_set_rx_line(bool low) {
    s_sim_rx_low = low;
}

void uart_proto_test_inject_overrun(void) {
    s_overruns++;
}

void uart_proto_init(void) {
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_tx_active = false;
    s_suspended = false;
    s_sim_tx_len = 0U;
    uart_proto_parser_init(&s_parser);
    note_activity();
    s_inited = true;
}

void uart_proto_deinit(void) {
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_tx_active = false;
    s_suspended = false;
    uart_proto_parser_init(&s_parser);
    s_inited = false;
}

bool uart_proto_write(const uint8_t *data, uint16_t len) {
    if (len == 0U) {
        return true;
    }
    if (data == 0 || !s_inited || (uint16_t)(s_sim_tx_len + len) > UART_TEST_TX_CAP) {
        return false;
    }
    if (s_suspended) {
        resume_now(power_off_ticks());
    }
    note_activity();
    memcpy(&s_sim_tx[s_sim_tx_len], data, len);
    s_sim_tx_len = (uint16_t)(s_sim_tx_len + len);
    return true;
}

void UART0_IRQHandler(void) {
}

#endif

bool uart_proto_is_inited(void) {
    return s_inited;
}

bool uart_proto_is_idle(void) {
    return (s_rx_head == s_rx_tail) && !s_tx_active && uart_proto_parser_is_idle(&s_parser);
}

bool uart_proto_is_suspended(void) {
    return s_suspended;
}

uint32_t uart_proto_overrun_count(void) {
    return s_overruns;
}

void uart_proto_expire_stale(uint32_t now_ticks) {
    if (s_rx_head == s_rx_tail) {
        (void)uart_proto_parser_expire(&s_parser, now_ticks);
    }
}

static void resume_now(uint32_t now) {
    if (!s_suspended) {
        return;
    }
    hal_resume_pins();
    s_suspended = false;
    s_last_activity = now;
}

static void suspend_now(uint32_t now) {
    uart_crit_t crit;

    uart_crit_enter(&crit);
    if (!s_suspended && s_rx_head == s_rx_tail && !s_tx_active
     && uart_proto_parser_is_idle(&s_parser) && policy_uart_idle_due(now, s_last_activity)) {
        hal_suspend_pins();
        s_suspended = true;
        if (rx_line_low()) {
            resume_now(now);
        }
    }
    uart_crit_exit(&crit);
}

void uart_proto_service_idle(uint32_t now_ticks) {
    if (!s_inited || s_suspended) {
        return;
    }
    if (!uart_proto_is_idle()) {
        power_off_schedule_wake(POLICY_UART_IDLE_TICKS);
        return;
    }
    if (policy_uart_idle_due(now_ticks, s_last_activity)) {
        suspend_now(now_ticks);
        return;
    }
    power_off_schedule_wake(POLICY_UART_IDLE_TICKS - policy_ticks_since(now_ticks, s_last_activity));
}

void uart_proto_on_rx_sense(void) {
    if (s_suspended) {
        resume_now(power_off_ticks());
    }
}

bool uart_proto_pop_cmd(uart_cmd_t *out) {
    uint8_t b;

    if (out == 0) {
        return false;
    }
    while (pop_rx_byte(&b)) {
        if (uart_proto_parser_feed_tick(&s_parser, b, power_off_ticks(), out)) {
            return true;
        }
    }
    return false;
}

bool uart_proto_send_caps(bool on) {
    uint8_t pkt[4];

    pkt[0] = UART_FRAME_START;
    pkt[1] = UART_TX_FLAG_CAPS;
    pkt[2] = on ? UART_TX_CAPS_ON : UART_TX_CAPS_OFF;
    pkt[3] = UART_FRAME_END;
    return uart_proto_write(pkt, (uint16_t)sizeof(pkt));
}

bool uart_proto_send_link_ready(uint8_t ch) {
    uint8_t pkt[4];

    pkt[0] = UART_FRAME_START;
    pkt[1] = UART_TX_FLAG_LINK_READY;
    pkt[2] = (ch < BOND_SLOTS) ? ch : 0U;
    pkt[3] = UART_FRAME_END;
    return uart_proto_write(pkt, (uint16_t)sizeof(pkt));
}

bool uart_proto_send_mode(uint8_t ch) {
    uint8_t pkt[4];

    pkt[0] = UART_FRAME_START;
    pkt[1] = UART_TX_FLAG_MODE;
#if defined(ENABLE_RF24) && ENABLE_RF24
    pkt[2] = (ch < BOND_SLOTS || ch == UART_MODE_RF24) ? ch : 0U;
#else
    pkt[2] = (ch < BOND_SLOTS) ? ch : 0U;
#endif
    pkt[3] = UART_FRAME_END;
    return uart_proto_write(pkt, (uint16_t)sizeof(pkt));
}

bool uart_proto_send_ble_name(const uint8_t name[BLE_NAME_MAX]) {
    uint8_t pkt[BLE_NAME_MAX + 3U];

    pkt[0] = UART_FRAME_START;
    pkt[1] = UART_TX_FLAG_BLE_NAME;
    memcpy(&pkt[2], name, BLE_NAME_MAX);
    pkt[BLE_NAME_MAX + 2U] = UART_FRAME_END;
    return uart_proto_write(pkt, (uint16_t)sizeof(pkt));
}

bool uart_proto_send_radio_info(uint8_t image_state) {
    const uint8_t pkt[8] = {
        UART_FRAME_START, UART_TX_FLAG_RADIO_INFO, BOARD_ID,
        BOARD_RADIO_VERSION_MAJOR, BOARD_RADIO_VERSION_MINOR, BOARD_RADIO_VERSION_PATCH,
        image_state, UART_FRAME_END
    };

    return uart_proto_write(pkt, (uint16_t)sizeof(pkt));
}
