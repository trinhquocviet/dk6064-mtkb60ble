# DK6064 — Hardware [VERIFIED unless tagged]

## Chips
- **MCU**: `STM32F401RBT6` (Cortex-M4F, 128 KB Flash, 64 KB RAM, LQFP-64). HSE **16 MHz** crystal (`PH0/PH1`).
- **Stock clocks**: `PLLM=16, PLLN=192, PLLP=4, PLLQ=4` -> SYSCLK 48, USB 48, APB1 24, APB2 48 MHz (from stock UF2 RCC writes).
- **Radio**: Raytac `MDBT40` (`SH6MDBT40`), `nRF51822` Cortex-M0, BLE + 2.4G. Stock firmware, read-protected -> **never erase**.
- **Battery**: `MX1.25` connector, **reversed polarity** vs common packs; PCB battery switch. Regulator/charger/divider part numbers **Unknown** (needed for power analysis).

## Pinout
| Function | Pins | Config |
| --- | --- | --- |
| Rows r0..r4 | `PA1, PA2, PA3, PA5, PA4` | `COL2ROW`; EXTI1,2,3,5,4. Scan: row driven LOW, cols pull-up, pressed = LOW. STOP wake: cols driven HIGH, rows pull-down + EXTI rising |
| Cols c0..c14 | `PB4, PC4, PC5, PB1, PA7, PC9, PB2, PB10, PB12, PB13, PB14, PB15, PC6, PC7, PC8` | |
| USART1 | `PA9` TX / `PA10` RX | AF7, 115200 8N1; `BRR 417` @48 MHz, `139` @16 MHz; RX wake = EXTI10 |
| `WK_PIN` | `PA15` | Push-pull; HIGH = radio awake, LOW = radio sleep (overrides JTDI; SWD kept) |
| VBUS detect | `PC14` | Input pull-down, HIGH = USB; EXTI14. **Never enable LSE** (`PC14 = OSC32_IN`) -> RTC uses LSI |
| USB | `PA11/PA12` | AF10; `GCCFG.NOVBUSSENS=1` (PA9 is UART TX) |
| LEDs | `PC3` ESC/power, `PB7` mode, `PB5` caps | All active LOW. **[VERIFIED 2026-11-28]** `LCTRL` LED stays steadily ON while BLE is connected even with `PB7` driven HIGH (OFF) -> driven by `MDBT40` (`nRF51822`), cannot be turned off by STM32 while BLE is active (only hardware removal of LED/resistor turns it off) |
| Haptic/backlight | `PA8` | Unused -> analog |

## Memory map
| Region | Range | Notes |
| --- | --- | --- |
| TinyUF2 0.8.0 | `0x08000000–0x0800BFFF` (S0–S2) | **NEVER write**. USB `239a:005d` `STM32_401_UF2_BL`, label `BLADEFLY`. `CURRENT.UF2` readback = all zeros (no backup from drive) |
| NV | `0x0800C000–0x0800FFFF` (S3, 16 KB) | 21 × 772 B wear-levelled slots |
| App | `0x08010000–0x0801FFFF` (S4, 64 KB) | `VTOR=0x08010000`, UF2 family `0x57755A57`, UF2 flags `0x2000` |
| Boot magic | RAM `0x2000FFFC` | write `0xF01669EF` + reset -> TinyUF2; app stack top `<= 0x2000FFF0` |

## Guardrails
- `scripts/bin2uf2.py` rejects targets `< 0x08010000`, size `> 64 KB`, stack overlapping `0x2000FFFC`.
- Keep `NOVBUSSENS=1`; never enable LSE; never erase nRF51822; check battery polarity.
