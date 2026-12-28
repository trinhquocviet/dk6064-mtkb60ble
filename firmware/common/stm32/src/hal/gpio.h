#ifndef HAL_GPIO_H
#define HAL_GPIO_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { GPIO_MODE_IN = 0U, GPIO_MODE_OUT = 1U, GPIO_MODE_AF = 2U, GPIO_MODE_ANALOG = 3U } gpio_mode_t;
typedef enum { GPIO_PULL_NONE = 0U, GPIO_PULL_UP = 1U, GPIO_PULL_DOWN = 2U } gpio_pull_t;
typedef enum { GPIO_SPEED_LOW = 0U, GPIO_SPEED_MED = 1U, GPIO_SPEED_FAST = 2U, GPIO_SPEED_HIGH = 3U } gpio_speed_t;

void gpio_clocks_init(void);
void gpio_cfg(uint8_t pin, gpio_mode_t mode, gpio_pull_t pull, gpio_speed_t speed, uint8_t af);
void gpio_write(uint8_t pin, bool high);
bool gpio_read(uint8_t pin);
void gpio_set_unused_analog(void);

#ifdef HOST_TEST
void gpio_test_reset(void);
void gpio_test_set_pin(uint8_t pin, bool high);
bool gpio_test_get_out(uint8_t pin);
gpio_mode_t gpio_test_get_mode(uint8_t pin);
#endif

#endif
