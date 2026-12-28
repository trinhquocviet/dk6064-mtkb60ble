#include "hal/gpio.h"
#include "board.h"

#ifndef HOST_TEST
#include "stm32f4xx.h"

static GPIO_TypeDef *port_ptr(uint8_t port_idx) {
    switch (port_idx) {
        case PIN_PORT_A:
            return GPIOA;
        case PIN_PORT_B:
            return GPIOB;
        case PIN_PORT_C:
            return GPIOC;
        case PIN_PORT_D:
            return GPIOD;
        case PIN_PORT_H:
            return GPIOH;
        default:
            return GPIOA;
    }
}

void gpio_clocks_init(void) {
    volatile uint32_t tmp;

    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN
                 | RCC_AHB1ENR_GPIOBEN
                 | RCC_AHB1ENR_GPIOCEN
                 | RCC_AHB1ENR_GPIOHEN;
    tmp = RCC->AHB1ENR;
    (void)tmp;
    __DSB();
}

void gpio_cfg(uint8_t pin, gpio_mode_t mode, gpio_pull_t pull, gpio_speed_t speed, uint8_t af) {
    GPIO_TypeDef *port = port_ptr(PIN_PORT(pin));
    uint32_t idx = (uint32_t)PIN_NUM(pin);
    uint32_t shift2 = idx * 2UL;
    uint32_t af_reg = idx >> 3U;
    uint32_t af_shift = (idx & 7UL) * 4UL;

    port->MODER = (port->MODER & ~(3UL << shift2)) | ((uint32_t)mode << shift2);
    port->PUPDR = (port->PUPDR & ~(3UL << shift2)) | ((uint32_t)pull << shift2);
    port->OSPEEDR = (port->OSPEEDR & ~(3UL << shift2)) | ((uint32_t)speed << shift2);
    if (mode == GPIO_MODE_AF) {
        port->AFR[af_reg] = (port->AFR[af_reg] & ~(0xFUL << af_shift)) | (((uint32_t)af & 0xFUL) << af_shift);
    }
}

void gpio_write(uint8_t pin, bool high) {
    GPIO_TypeDef *port = port_ptr(PIN_PORT(pin));
    uint32_t idx = (uint32_t)PIN_NUM(pin);

    if (high) {
        port->BSRR = (1UL << idx);
    } else {
        port->BSRR = (1UL << (idx + 16UL));
    }
}

bool gpio_read(uint8_t pin) {
    const GPIO_TypeDef *port = port_ptr(PIN_PORT(pin));
    uint32_t idx = (uint32_t)PIN_NUM(pin);

    return (port->IDR & (1UL << idx)) != 0UL;
}

#else
#define HOST_PIN_COUNT 80U
static bool s_host_in[HOST_PIN_COUNT];
static bool s_host_out[HOST_PIN_COUNT];
static bool s_host_is_out[HOST_PIN_COUNT];
static gpio_mode_t s_host_mode[HOST_PIN_COUNT];
static bool s_host_init_done = false;

static void host_ensure_init(void) {
    uint32_t i;

    if (!s_host_init_done) {
        for (i = 0U; i < HOST_PIN_COUNT; ++i) {
            s_host_in[i] = true;
            s_host_out[i] = true;
            s_host_is_out[i] = false;
            s_host_mode[i] = GPIO_MODE_IN;
        }
        s_host_init_done = true;
    }
}

void gpio_test_reset(void) {
    s_host_init_done = false;
    host_ensure_init();
}

void gpio_test_set_pin(uint8_t pin, bool high) {
    host_ensure_init();
    if (pin < HOST_PIN_COUNT) {
        s_host_in[pin] = high;
    }
}

bool gpio_test_get_out(uint8_t pin) {
    host_ensure_init();
    return (pin < HOST_PIN_COUNT) ? s_host_out[pin] : false;
}

gpio_mode_t gpio_test_get_mode(uint8_t pin) {
    host_ensure_init();
    return (pin < HOST_PIN_COUNT) ? s_host_mode[pin] : GPIO_MODE_IN;
}

void gpio_clocks_init(void) {
    host_ensure_init();
}

void gpio_cfg(uint8_t pin, gpio_mode_t mode, gpio_pull_t pull, gpio_speed_t speed, uint8_t af) {
    (void)speed;
    (void)af;
    host_ensure_init();
    if (pin < HOST_PIN_COUNT) {
        s_host_mode[pin] = mode;
        s_host_is_out[pin] = (mode == GPIO_MODE_OUT);
        if (mode == GPIO_MODE_IN) {
            if (pull == GPIO_PULL_UP) {
                s_host_in[pin] = true;
            } else if (pull == GPIO_PULL_DOWN) {
                s_host_in[pin] = false;
            }
        }
    }
}

void gpio_write(uint8_t pin, bool high) {
    host_ensure_init();
    if (pin < HOST_PIN_COUNT) {
        s_host_out[pin] = high;
    }
}

bool gpio_read(uint8_t pin) {
    host_ensure_init();
    if (pin >= HOST_PIN_COUNT) {
        return true;
    }
    return s_host_is_out[pin] ? s_host_out[pin] : s_host_in[pin];
}
#endif

void gpio_set_unused_analog(void) {
    static const uint8_t unused_pins[] = { BOARD_UNUSED_PINS };
    uint32_t i;

    for (i = 0U; i < (uint32_t)(sizeof(unused_pins) / sizeof(unused_pins[0])); ++i) {
        gpio_cfg(unused_pins[i], GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
    }
#ifndef HOST_TEST
    {
        volatile uint32_t tmp;

        RCC->AHB1ENR |= RCC_AHB1ENR_GPIODEN;
        tmp = RCC->AHB1ENR;
        (void)tmp;
        __DSB();
        GPIOD->MODER |= (3UL << (2U * 2U));
        GPIOD->PUPDR &= ~(3UL << (2U * 2U));
        RCC->AHB1ENR &= ~RCC_AHB1ENR_GPIODEN;
        tmp = RCC->AHB1ENR;
        (void)tmp;
    }
#else
    gpio_cfg(PD(2U), GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
#endif
}
