#include "hal/gpio.h"
#include "board_mtkb60ble.h"
#include "stm32f4xx.h"

static GPIO_TypeDef *port_regs(uint8_t port) {
    return (GPIO_TypeDef *)(GPIOA_BASE + ((uint32_t)port * 0x0400UL));
}

void gpio_clocks_init(void) {
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN |
                    RCC_AHB1ENR_GPIOCEN | RCC_AHB1ENR_GPIODEN |
                    RCC_AHB1ENR_GPIOEEN | RCC_AHB1ENR_GPIOHEN;
    (void)RCC->AHB1ENR;
}

void gpio_cfg(uint8_t pin_def, gpio_mode_t mode, gpio_pull_t pull, gpio_speed_t speed, uint8_t af) {
    GPIO_TypeDef *g = port_regs(PIN_PORT(pin_def));
    uint32_t pin = PIN_NUM(pin_def);
    uint32_t shift2 = pin * 2U;

    g->MODER = (g->MODER & ~(3UL << shift2)) | ((uint32_t)mode << shift2);
    g->PUPDR = (g->PUPDR & ~(3UL << shift2)) | ((uint32_t)pull << shift2);
    g->OSPEEDR = (g->OSPEEDR & ~(3UL << shift2)) | ((uint32_t)speed << shift2);
    g->OTYPER &= ~(1UL << pin); /* always push-pull */

    if (mode == GPIO_MODE_AF) {
        uint32_t afr_idx = pin >> 3;
        uint32_t afr_shift = (pin & 7U) * 4U;
        g->AFR[afr_idx] = (g->AFR[afr_idx] & ~(0xFUL << afr_shift)) | ((uint32_t)(af & 0x0FU) << afr_shift);
    }
}

void gpio_write(uint8_t pin_def, bool high) {
    GPIO_TypeDef *g = port_regs(PIN_PORT(pin_def));
    uint32_t pin = PIN_NUM(pin_def);
    if (high) {
        g->BSRR = (1UL << pin);
    } else {
        g->BSRR = (1UL << (pin + 16U));
    }
}

bool gpio_read(uint8_t pin_def) {
    GPIO_TypeDef *g = port_regs(PIN_PORT(pin_def));
    uint32_t pin = PIN_NUM(pin_def);
    return (g->IDR & (1UL << pin)) != 0U;
}

static bool is_reserved_pin(uint8_t port, uint8_t pin) {
    uint8_t p = PIN_DEF(port, pin);
    if (p == ROW_PIN_0 || p == ROW_PIN_1 || p == ROW_PIN_2 || p == ROW_PIN_3 || p == ROW_PIN_4) return true;
    if (p == COL_PIN_0 || p == COL_PIN_1 || p == COL_PIN_2 || p == COL_PIN_3 || p == COL_PIN_4 ||
        p == COL_PIN_5 || p == COL_PIN_6 || p == COL_PIN_7 || p == COL_PIN_8 || p == COL_PIN_9 ||
        p == COL_PIN_10 || p == COL_PIN_11 || p == COL_PIN_12 || p == COL_PIN_13 || p == COL_PIN_14) return true;
    if (p == PIN_UART_TX || p == PIN_UART_RX || p == PIN_USB_DM || p == PIN_USB_DP ||
        p == PIN_BLE_WK || p == PIN_USB_VBUS_DET) return true;
    if (p == PIN_LED_POWER || p == PIN_LED_MODE || p == PIN_LED_CAPS) return true;
    /* Keep SWD PA13/PA14 intact so debugger access is never locked out */
    if (port == PORT_A && (pin == 13U || pin == 14U)) return true;
    /* Keep PH0/PH1 HSE crystal pins untouched */
    if (port == PORT_H && (pin == 0U || pin == 1U)) return true;
    /* Unpopulated PA7 (WS2812), PC9, PB0 (ADC1_IN8 Analog), PD*, PE* are swept to Analog */
    return false;
}

void gpio_set_unused_analog(void) {
    static const uint8_t ports[] = { PORT_A, PORT_B, PORT_C, PORT_D, PORT_E };
    for (uint32_t i = 0; i < sizeof(ports); i++) {
        uint8_t port = ports[i];
        for (uint8_t pin = 0; pin < 16U; pin++) {
            if (!is_reserved_pin(port, pin)) {
                gpio_cfg(PIN_DEF(port, pin), GPIO_MODE_ANALOG, GPIO_PULL_NONE, GPIO_SPEED_LOW, 0U);
            }
        }
    }
    /* Turn off peripheral clocks for unused ports D & E after setting Analog mode */
    RCC->AHB1ENR &= ~(RCC_AHB1ENR_GPIODEN | RCC_AHB1ENR_GPIOEEN);
}
