# DK6064 Hardware

The **DK6064** is a 60/64 % wired and wireless mechanical keyboard PCB with two chips: an `STM32F401RBT6` main MCU (matrix, USB, keymap, power management) and a Raytac `MDBT40` module (`nRF51822`) for Bluetooth and 2.4 GHz. The two talk over UART.

## Specifications

| Component | Details |
| --- | --- |
| Main MCU | STMicroelectronics `STM32F401RBT6` — Cortex-M4F, 128 KB Flash, 64 KB RAM, LQFP-64, 16 MHz HSE crystal |
| Wireless module | Raytac `MDBT40` (FCC ID `SH6MDBT40`), Nordic `nRF51822` (Cortex-M0), BLE + 2.4 GHz, stock firmware (do not erase) |
| Matrix | 5 rows × 15 columns, `COL2ROW` |
| USB | Type-C, VID `0x45D4`, PID `0x0111`, product `DK6064`, serial `vial:f64c2b3c` |
| Bootloader | TinyUF2 0.8.0 (USB `239a:005d`, drive label `BLADEFLY`) |
| Battery connector | `MX1.25` (JST 1.25 mm) — **reversed polarity** compared to common packs; physical battery switch on the PCB |

> [!CAUTION]
> Check the battery connector polarity with a multimeter before plugging in a LiPo pack, and test the PCB over USB before soldering switches or closing the case.

## Pinout

| Function | Pins | Notes |
| --- | --- | --- |
| Matrix rows (5) | `PA1, PA2, PA3, PA5, PA4` | Row 3 = `PA5`, row 4 = `PA4`; one EXTI line per row (1–5) |
| Matrix columns (15) | `PB4, PC4, PC5, PB1, PA7, PC9, PB2, PB10, PB12, PB13, PB14, PB15, PC6, PC7, PC8` | Pull-up while scanning; pressed = LOW |
| UART to nRF51822 | `PA9` TX / `PA10` RX | `USART1`, 115200 8N1 |
| BLE wake (`WK_PIN`) | `PA15` | HIGH = radio awake, LOW = radio asleep |
| USB VBUS detect | `PC14` | HIGH = cable plugged in. `PC14` is also `OSC32_IN`, so the 32 kHz crystal (LSE) must never be enabled |
| USB data | `PA11` / `PA12` | VBUS sensing disabled (`PA9` is UART TX) |
| ESC / power LED | `PC3` | Active LOW |
| Mode / LCtrl LED | `PB7` | Active LOW |
| Caps Lock LED | `PB5` | Active LOW |
| Haptic / backlight | `PA8` | Unused, kept low/analog |

## Flash memory map

| Range | Size | Content | Rule |
| --- | --- | --- | --- |
| `0x08000000–0x0800BFFF` | 48 KB | TinyUF2 bootloader | **Never erase or overwrite** |
| `0x0800C000–0x0800FFFF` | 16 KB | Settings and keymap (NV, wear-levelled) | Written by firmware only |
| `0x08010000–0x0801FFFF` | 64 KB | Application firmware | UF2 family `0x57755A57` |

- Bootloader entry from firmware: write `0xF01669EF` to RAM `0x2000FFFC` and reset.
- TinyUF2 cannot read the installed firmware back (`CURRENT.UF2` reads as zeros). Always keep the `.uf2` you flashed.

## LEDs

| LED | USB | Bluetooth (custom firmware) | Bluetooth (stock firmware) |
| --- | --- | --- | --- |
| ESC (`PC3`) | On | Short 120 ms pulse on wake, otherwise off | On while awake |
| Mode (`PB7`) | On | Off | Off |
| Caps (`PB5`) | Caps Lock state | Caps Lock state (while awake) | Caps Lock state |

All LEDs are off in sleep and Soft-Lock.
