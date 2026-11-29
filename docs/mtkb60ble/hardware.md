# MTKB60BLE Hardware

STM32 pinout, clocks, bootloader and UART facts were taken from the stock firmware dump and then checked on hardware where noted.

## Overview

| Component | Details |
| --- | --- |
| Main MCU | `STM32F401RBT6` (Cortex-M4F, LQFP-64, 64 KB RAM; the bootloader exposes 256 KB flash) |
| Radio sub-board | Labelled "TNT-BT M V2" (maker unknown) |
| Radio SoC | `nRF51822-QFAA` (QFN48, Cortex-M0, 256 KB flash, 16 KB RAM) |
| Crystal | 16 MHz HSE (`PH0` / `PH1`); no 32 kHz crystal may be enabled |
| USB identity | VID `0x1915`, PID `0x520B`, `"MTKB"` / `"60%BLE"` |
| Vial | Protocol 6, VIA 9, 5 × 15 matrix, 5 layers; UID `6cd9a65ae8a37a8c` (custom), `6cd9a65ae8a37a8b` (stock) |
| Battery / charger | LiPo, TP4056 charger |

## Pinout

| Function | Pins | Notes |
| --- | --- | --- |
| Matrix rows `r0..r4` | `PA1, PA2, PA3, PA4, PA5` | `COL2ROW`, EXTI lines 1–5 |
| Matrix columns `c0..c14` | `PC13, PC14, PB4, PB9, PC7, PC8, PB15, PB14, PB6, PC4, PC5, PB1, PB2, PB10, PC6` | Pull-up while scanning; pressed = LOW |
| UART to nRF51822 | `PA9` TX / `PA10` RX | `USART1`, 115200 8N1 |
| Radio wake | `PA15` | HIGH = awake; the module sleeps on a HIGH-to-LOW edge |
| USB VBUS detect | `PC10` | HIGH = cable; shares EXTI10 with `PA10` |
| USB data | `PA11` / `PA12` | VBUS sensing disabled |
| ESC LED | `PC11` | Active LOW |
| Caps Lock LED | `PB8` | Active LOW |
| Left Ctrl LED | — | Driven by the radio module |
| `PA8` | — | Driven by stock firmware; no visible LED |
| `PB0` | — | Stock battery ADC input, but tied to ground on this PCB |
| `PA7` | — | Stock RGB driver output; no RGB LEDs fitted |
| SWD / reset | `PA13` / `PA14`, reset pad | |

Not yet known: battery connector type and polarity, SWD test pads, radio read-out protection, 2.4 GHz pairing details.

## Flash map and bootloader

| Range | Content | Rule |
| --- | --- | --- |
| `0x08000000–0x0800BFFF` | Plum UF2 Bootloader 0.0.1 | Never overwrite |
| `0x0800C000–0x0800FFFF` | Settings (Sector 3) | Ignored by the bootloader; written by firmware only |
| `0x08010000–0x0801FFFF` | Application (Sector 4) | UF2 family `0xABCDF401` |
| `0x08020000–0x0803FFFF` | Sector 5 (used by stock) | Not used by the custom firmware |

- Bootloader drive: `STM32F4Plum` (USB `239A:005D`), 60 s idle timeout.
- Entry from firmware: write `0xC220B134` to RAM `0x2000FC00` and reset. The application stack must stay at or below `0x2000FBF0`.

## UART protocol (115200 8N1)

| Direction | Frame | Meaning |
| --- | --- | --- |
| STM32 → nRF | `FD 00 <mods> 00 <k0..k5> FF` | 6-key keyboard report |
| STM32 → nRF | `FD 0B <lo> <hi> FF` | Consumer control |
| STM32 → nRF | `FD 0C <lo> <hi> FF` | System control |
| STM32 → nRF | `FD <cmd> 01×8 FF` | `04` unpair, `07..09` Bluetooth 1–3, `0A` 2.4 GHz (`0E` firmware update mode — **never send**) |
| STM32 → nRF | `FD 0D <percent> 00 FF` | Battery level |
| nRF → STM32 | `FD <flag> <state> FF` | `1` Caps Lock, `2` channel blink hint, `3` both |
