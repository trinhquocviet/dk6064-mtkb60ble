# `firmware/common/stm32/src/hal/gpio.c` & `gpio.h`

## Purpose
Direct CMSIS GPIO port configuration, atomic `BSRR` output writes, input reads, and unused-pin Analog sweep (`PA7`, `PA8`, `PC9`, `PB0`, and unconnected pads) for minimum sleep leakage.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `gpio_mode_t` | `enum` | `GPIO_MODE_IN`, `GPIO_MODE_OUT`, `GPIO_MODE_AF`, `GPIO_MODE_ANALOG` |
| `gpio_pull_t` | `enum` | `GPIO_PULL_NONE`, `GPIO_PULL_UP`, `GPIO_PULL_DOWN` |
| `gpio_speed_t` | `enum` | `GPIO_SPEED_LOW`, `GPIO_SPEED_MED`, `GPIO_SPEED_FAST`, `GPIO_SPEED_HIGH` |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `gpio_clocks_init` | `void -> void` | Enables `GPIOA/B/C/H` AHB1 clocks with read-back + `__DSB()`. |
| `gpio_cfg` | `(uint8_t pin, gpio_mode_t mode, gpio_pull_t pull, gpio_speed_t speed, uint8_t af) -> void` | Updates `MODER`, `PUPDR`, `OSPEEDR`, and `AFR[0..1]` for the encoded pin. |
| `gpio_write` | `(uint8_t pin, bool high) -> void` | Atomic `BSRR` set/reset write. |
| `gpio_read` | `(uint8_t pin) -> bool` | Reads pin state from `IDR` (or virtual pin state in `HOST_TEST`). |
| `gpio_set_unused_analog` | `void -> void` | Sets the pins listed by `BOARD_UNUSED_PINS` in the board `board.h`. MTKB60BLE value: unpopulated/unused pins (`PA0/6/7/8`, `PB0/3/5/7/11/12/13`, `PC0/1/2/3/9/12/15`) plus `PA11/PA12` (`USB_DM`/`USB_DP`) on cold boot to `GPIO_MODE_ANALOG`, `GPIO_PULL_NONE`, and configures `PD2` (`GPIOD` pin 2) to `GPIO_MODE_ANALOG` (`GPIO_PULL_NONE`) while briefly enabling and then clearing `RCC_AHB1ENR_GPIODEN` so the `GPIOD` peripheral clock stays off (`usb_stack_start()` reconfigures `PA11/PA12` to `AF10` when VBUS is present; skips SWD `PA13/14`, HSE `PH0/1`, `WK_PIN` `PA15`, matrix, UART, LEDs, and `VBUS`). |
| `gpio_test_reset`, `gpio_test_set_pin`, `gpio_test_get_out`, `gpio_test_get_mode` | `HOST_TEST` helpers | Reset 80-pin virtual GPIO array (`PA..PD` + `PH`, default released/HIGH, `GPIO_MODE_IN`), inject virtual input levels, and read virtual output/mode state. |

## Hardware Registers & Notes
- Touches `RCC->AHB1ENR` (with readback) and `GPIOx->{MODER,PUPDR,OSPEEDR,AFR,BSRR,IDR}`.
- `port_ptr()` maps `PIN_PORT_D -> GPIOD` cleanly, while `GPIOD` AHB1 clock stays gated off outside `gpio_set_unused_analog()` to save power.
