#ifndef HAL_GPIO_H
#define HAL_GPIO_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    GPIO_MODE_IN = 0,
    GPIO_MODE_OUT = 1,
    GPIO_MODE_AF = 2,
    GPIO_MODE_ANALOG = 3
} gpio_mode_t;

typedef enum {
    GPIO_PULL_NONE = 0,
    GPIO_PULL_UP = 1,
    GPIO_PULL_DOWN = 2
} gpio_pull_t;

typedef enum {
    GPIO_SPEED_LOW = 0,
    GPIO_SPEED_MED = 1,
    GPIO_SPEED_FAST = 2,
    GPIO_SPEED_HIGH = 3
} gpio_speed_t;

void gpio_clocks_init(void);
void gpio_cfg(uint8_t pin_def, gpio_mode_t mode, gpio_pull_t pull, gpio_speed_t speed, uint8_t af);
void gpio_write(uint8_t pin_def, bool high);
bool gpio_read(uint8_t pin_def);
void gpio_set_unused_analog(void);

#endif /* HAL_GPIO_H */
