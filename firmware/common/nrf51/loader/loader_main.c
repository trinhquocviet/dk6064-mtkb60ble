#include "board_nrf51.h"
#include "loader_core.h"

#include "nrf.h"
#include "nrf_sdm.h"

#define PROTECT_BELOW_APP 0x0FFFFFFFUL
#define TICKS_PER_MS 31UL
#define LISTEN_TICKS (30UL * TICKS_PER_MS)
#define GAP_TICKS (10UL * TICKS_PER_MS)
#define SILENT_TICKS (10000UL * TICKS_PER_MS)
#define SESSION_TICKS (60000UL * TICKS_PER_MS)
#define PIN_CNF_RESET 0x00000002UL

#if BOARD_WK_PULSE
#define WK_INPUT_CNF (GPIO_PIN_CNF_DIR_Input << GPIO_PIN_CNF_DIR_Pos)
#define WK_SENSE_CNF (GPIO_PIN_CNF_SENSE_High << GPIO_PIN_CNF_SENSE_Pos)
#else
#define WK_INPUT_CNF (GPIO_PIN_CNF_PULL_Pulldown << GPIO_PIN_CNF_PULL_Pos)
#define WK_SENSE_CNF ((GPIO_PIN_CNF_SENSE_High << GPIO_PIN_CNF_SENSE_Pos) | (GPIO_PIN_CNF_PULL_Pulldown << GPIO_PIN_CNF_PULL_Pos))
#endif
#define UART_RX_SENSE_CNF ((GPIO_PIN_CNF_PULL_Pullup << GPIO_PIN_CNF_PULL_Pos) | (GPIO_PIN_CNF_SENSE_Low << GPIO_PIN_CNF_SENSE_Pos))

static loader_t s_loader;
static uint16_t s_last_count;

static void nvmc_wait(void) {
    while (NRF_NVMC->READY == NVMC_READY_READY_Busy) {
    }
}

static void nvmc_mode(uint32_t mode) {
    NRF_NVMC->CONFIG = mode;
    nvmc_wait();
}

static bool writable(uint32_t addr, uint32_t len) {
    return addr >= RADIO_APP_BASE && addr + len <= RADIO_RECORD_ADDR + RADIO_FLASH_PAGE;
}

static void hw_erase_page(uint32_t addr) {
    if (!writable(addr, RADIO_FLASH_PAGE)) {
        return;
    }
    nvmc_mode(NVMC_CONFIG_WEN_Een);
    NRF_NVMC->ERASEPAGE = addr;
    nvmc_wait();
    nvmc_mode(NVMC_CONFIG_WEN_Ren);
}

static void hw_write_words(uint32_t addr, const uint32_t *src, uint32_t words) {
    uint32_t i;

    if (!writable(addr, words * 4UL)) {
        return;
    }
    nvmc_mode(NVMC_CONFIG_WEN_Wen);
    for (i = 0UL; i < words; ++i) {
        ((volatile uint32_t *)(uintptr_t)addr)[i] = src[i];
        nvmc_wait();
    }
    nvmc_mode(NVMC_CONFIG_WEN_Ren);
}

static const uint8_t *hw_flash(uint32_t addr) {
    return (const uint8_t *)(uintptr_t)addr;
}

static void hw_send(const uint8_t *data, uint8_t len) {
    uint8_t i;

    NRF_UART0->TASKS_STARTTX = 1UL;
    for (i = 0U; i < len; ++i) {
        NRF_UART0->EVENTS_TXDRDY = 0UL;
        NRF_UART0->TXD = data[i];
        while (NRF_UART0->EVENTS_TXDRDY == 0UL) {
        }
    }
    NRF_UART0->TASKS_STOPTX = 1UL;
}

static const loader_ops_t s_ops = {
    .send = hw_send,
    .erase_page = hw_erase_page,
    .write_words = hw_write_words,
    .flash = hw_flash
};

static void hw_start(void) {
    NRF_CLOCK->EVENTS_HFCLKSTARTED = 0UL;
    NRF_CLOCK->TASKS_HFCLKSTART = 1UL;
    while (NRF_CLOCK->EVENTS_HFCLKSTARTED == 0UL) {
    }
    NRF_TIMER1->MODE = TIMER_MODE_MODE_Timer;
    NRF_TIMER1->BITMODE = TIMER_BITMODE_BITMODE_16Bit;
    NRF_TIMER1->PRESCALER = 9UL;
    NRF_TIMER1->TASKS_CLEAR = 1UL;
    NRF_TIMER1->TASKS_START = 1UL;
    s_last_count = 0U;

    NRF_GPIO->OUTSET = 1UL << PIN_UART_TX;
    NRF_GPIO->PIN_CNF[PIN_UART_TX] = (GPIO_PIN_CNF_DIR_Output << GPIO_PIN_CNF_DIR_Pos)
                                   | (GPIO_PIN_CNF_INPUT_Disconnect << GPIO_PIN_CNF_INPUT_Pos);
    NRF_GPIO->PIN_CNF[PIN_UART_RX] = 0UL;
    NRF_UART0->PSELTXD = PIN_UART_TX;
    NRF_UART0->PSELRXD = PIN_UART_RX;
    NRF_UART0->BAUDRATE = UART_BAUDRATE_BAUDRATE_Baud115200;
    NRF_UART0->EVENTS_RXDRDY = 0UL;
    NRF_UART0->ENABLE = UART_ENABLE_ENABLE_Enabled;
    NRF_UART0->TASKS_STARTRX = 1UL;
}

static void hw_stop(void) {
    NRF_UART0->TASKS_STOPRX = 1UL;
    NRF_UART0->TASKS_STOPTX = 1UL;
    NRF_UART0->ENABLE = UART_ENABLE_ENABLE_Disabled;
    NRF_UART0->EVENTS_RXDRDY = 0UL;
    NRF_UART0->EVENTS_TXDRDY = 0UL;
    NRF_UART0->EVENTS_ERROR = 0UL;
    NRF_UART0->ERRORSRC = 0x0FUL;
    NRF_UART0->PSELTXD = 0xFFFFFFFFUL;
    NRF_UART0->PSELRXD = 0xFFFFFFFFUL;
    NRF_GPIO->PIN_CNF[PIN_UART_TX] = PIN_CNF_RESET;
    NRF_GPIO->PIN_CNF[PIN_UART_RX] = PIN_CNF_RESET;
    NRF_TIMER1->TASKS_STOP = 1UL;
    NRF_TIMER1->TASKS_SHUTDOWN = 1UL;
    NRF_CLOCK->TASKS_HFCLKSTOP = 1UL;
    NRF_CLOCK->EVENTS_HFCLKSTARTED = 0UL;
}

static uint32_t ticks_passed(void) {
    uint16_t now;
    uint16_t delta;

    NRF_TIMER1->TASKS_CAPTURE[0] = 1UL;
    now = (uint16_t)NRF_TIMER1->CC[0];
    delta = (uint16_t)(now - s_last_count);
    s_last_count = now;
    return delta;
}

static void __attribute__((noreturn)) jump_to_app(void) {
    const uint32_t *vec = (const uint32_t *)(uintptr_t)RADIO_APP_BASE;

    __asm volatile("msr msp, %0\n bx %1" : : "r"(vec[0]), "r"(vec[1]));
    __builtin_unreachable();
}

static void start_app(bool woke_up) {
    if (sd_softdevice_vector_table_base_set(RADIO_APP_BASE) != NRF_SUCCESS) {
        NVIC_SystemReset();
    }
    loader_note_boot(&s_loader, woke_up);
    jump_to_app();
}

static void __attribute__((noreturn)) power_down(void) {
    uint32_t settle;
    bool wk_high;

    NRF_GPIO->PIN_CNF[PIN_WK] = WK_INPUT_CNF;
    for (settle = 0UL; settle < 32UL; ++settle) {
        __NOP();
    }
    wk_high = (NRF_GPIO->IN & (1UL << PIN_WK)) != 0UL;
    if (loader_power_down_wake_mode(wk_high) == LOADER_WAKE_UART_LOW) {
        NRF_GPIO->PIN_CNF[PIN_WK] = PIN_CNF_RESET;
        NRF_GPIO->PIN_CNF[PIN_UART_RX] = UART_RX_SENSE_CNF;
    } else {
        NRF_GPIO->PIN_CNF[PIN_UART_RX] = PIN_CNF_RESET;
        NRF_GPIO->PIN_CNF[PIN_WK] = WK_SENSE_CNF;
    }
    NRF_POWER->SYSTEMOFF = 1UL;
    for (;;) {
        __WFE();
    }
}

static bool poll_uart(uint32_t *quiet) {
    if (NRF_UART0->EVENTS_ERROR != 0UL) {
        NRF_UART0->EVENTS_ERROR = 0UL;
        NRF_UART0->ERRORSRC = 0x0FUL;
        loader_drop_partial(&s_loader);
    }
    if (NRF_UART0->EVENTS_RXDRDY == 0UL) {
        return false;
    }
    NRF_UART0->EVENTS_RXDRDY = 0UL;
    if (*quiet > GAP_TICKS) {
        loader_drop_partial(&s_loader);
    }
    *quiet = 0UL;
    return loader_feed(&s_loader, (uint8_t)(NRF_UART0->RXD & 0xFFUL));
}

static void serve(uint32_t limit) {
    uint32_t idle = 0UL;
    uint32_t quiet = 0UL;

    hw_start();
    while (idle < limit && !s_loader.boot_requested) {
        uint32_t dt = ticks_passed();

        idle += dt;
        quiet += dt;
        if (poll_uart(&quiet)) {
            idle = 0UL;
            if (s_loader.greeted) {
                limit = SESSION_TICKS;
            }
        }
    }
    hw_stop();
}

int main(void) {
    uint32_t reason = NRF_POWER->RESETREAS;
    uint32_t mark = NRF_POWER->GPREGRET & 0xFFUL;
    bool woke_up = (reason & POWER_RESETREAS_OFF_Msk) != 0UL;
    bool bootable;

    NRF_POWER->RESETREAS = reason;
    NRF_MPU->PROTENSET0 = PROTECT_BELOW_APP;
    loader_init(&s_loader, &s_ops, BOARD_ID);
    if (mark == RADIO_GPREGRET_ENTER || mark == RADIO_GPREGRET_CONFIRM) {
        NRF_POWER->GPREGRET = 0UL;
    }
    if (mark == RADIO_GPREGRET_CONFIRM) {
        loader_confirm(&s_loader);
    }
    bootable = loader_can_boot(&s_loader);
    if (!bootable || mark == RADIO_GPREGRET_ENTER) {
        serve(SILENT_TICKS);
    } else if (!woke_up && mark != RADIO_GPREGRET_CONFIRM) {
        serve(LISTEN_TICKS);
    }
    if (loader_can_boot(&s_loader)) {
        start_app(woke_up);
    }
    power_down();
}
