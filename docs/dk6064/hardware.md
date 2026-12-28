# DK6064 Hardware

DK6064 pairs an `STM32F401RBT6` main MCU with a Raytac `MDBT40-P` (`U3`, `nRF51822-QFAA`) wireless module over UART.

> [!CAUTION]
> - Do not mix pinouts or firmware between DK6064 and MTKB60BLE (radio UART TX/RX are swapped).
> - Check battery `MX1.25` polarity with a multimeter before attaching a Li-Po pack (**reversed polarity** relative to common packs).
> - **3.6 V max** on both chips; never connect `5 V` or a probe's `3V3` while USB-C or battery is connected; never wire a separate `NRST` line to `MDBT40-P` (pin 23 is shared `SWDIO/nRESET`).

## Specifications

| Component | Details |
| --- | --- |
| Main MCU | `STM32F401RBT6` (Cortex-M4F, 128 KB nominal / 256 KB readable Flash, 64 KB RAM, LQFP-64, 16 MHz HSE) |
| Wireless module (`U3`) | Raytac `MDBT40-P` (`nRF51822-QFAA`, PCB antenna, EMI shield, `S130 v2.0.1` preserved) |
| Matrix | `5 x 15` `COL2ROW` |
| USB | USB-C, `0x45D4:0x0111`, product `DK6064` |
| Bootloader | TinyUF2 `0.8.0` (`239A:005D`, drive `BLADEFLY`, family `0x57755A57`; `CURRENT.UF2` reads zeros) |
| Battery | `MX1.25` reversed polarity + physical PCB `ON/OFF` switch |

## STM32F401RBT6 Pinout

| Function | Pins | Notes |
| --- | --- | --- |
| Matrix rows `r0..r4` | `PA1, PA2, PA3, PA5, PA4` | `r3`/`r4` swapped vs MTKB60BLE (`EXTI1,2,3,5,4`) |
| Matrix cols `c0..c14` | `PB4, PC4, PC5, PB1, PA7, PC9, PB2, PB10, PB12, PB13, PB14, PB15, PC6, PC7, PC8` | Input pull-up during scan; pressed = LOW |
| UART to nRF51822 | `PA9` TX / `PA10` RX | `USART1` `115200 8N1`; radio RX `P0.09`, TX `P0.11` (**swapped vs MTKB60BLE**) |
| BLE wake (`WK_PIN`) | `PA15` | Connected to radio `P0.00`, `P0.01`, and active-HIGH `LCTRL` LED (pulse-wake mode on DK6064) |
| USB VBUS detect | `PC14` | `EXTI14`, HIGH = USB plugged. **Never enable LSE** (`PC14 = OSC32_IN`) |
| USB data | `PA11` / `PA12` | AF10, `NOVBUSSENS=1` |
| LEDs | `PC3` ESC, `PB5` Caps (active LOW); `PA15` `LCTRL` (active HIGH) | `PB7` has no visible LED |
| Unused | `PA8`, `PB7`, `PD2` | Configured as `Analog` |

## `MDBT40-P` (`U3`) Pads & Empty 7-Pin Header

![MDBT40-P pad map, DK6064 rear view](./assets/mdbt40-p-pads.svg)

All 42 castellated pads of `MDBT40-P` are accessible around the module perimeter (do not remove the EMI shield). Rear PCB view (antenna at bottom): right edge `1..12` (B->T), top edge `13..25` (R->L), left edge `26..42` (T->B).

| `MDBT40-P` Pad | Signal | Board Connection |
| --- | --- | --- |
| `1, 2, 13, 25, 42` | `GND` | Ground (`42` -> BLE SWD pin 1) |
| `3`, `14` | `AVDD`, `VDD` | `3V3` (`3` -> BLE SWD pin 2) |
| `17`, `18` | `P0.00`, `P0.01` | Shared `WK_PIN` net (`PA15` + `LCTRL` LED) |
| `27`, `29` | `P0.09`, `P0.11` | UART RX (<- `PA9`), UART TX (-> `PA10`) |
| `35`, `36` | `SWDIO/nRESET`, `SWDCLK` | BLE SWD pin 3, pin 4 |

The unpopulated 7-pin footprint right of `U3` is a **tap on the STM32-to-radio link** (rear view, L->R): `1=PA9`, `2..3=PA15`, `4=PA10`, `5=VDD`, `6=GND`, `7=NC`. Never drive pad `4` while `U3` drives TX, and never send `0x0E` on pad `1`.

## Debug & Reset Headers

![DK6064 reset and SWD pads](./assets/gpio-reset-pads.svg)

Rear PCB view (antenna down) numbers 4-pin headers `1..4` **right-to-left** from the square `GND` pad (the diagram above is rotated 180° so square `GND` is on the left).

| Header | Pin 1 (square) | Pin 2 | Pin 3 | Pin 4 |
| --- | --- | --- | --- | --- |
| STM32 Reset (by 16 MHz XTAL) | `GND` | `NRST` (Pin 7, round) | — | — |
| STM32 SWD (below MCU) | `GND` | `3V3` | `SWDIO` (`PA13`) | `SWCLK` (`PA14`) |
| BLE SWD (left of `U3`) | `GND` | `3V3` | `SWDIO/nRESET` (Pad 35) | `SWDCLK` (Pad 36) |

## Flash Memory Map

| Range | Size | Content | Rule |
| --- | --- | --- | --- |
| `0x08000000..0x0800BFFF` | 48 KB | TinyUF2 `0.8.0` bootloader | **Never erase or write** |
| `0x0800C000..0x0800FFFF` | 16 KB | Sector 3 NV settings & keymap | Firmware managed |
| `0x08010000..0x0801FFFF` | 64 KB | Application firmware (`0x57755A57`) | `_estack <= 0x2000FFF0`, magic `0xF01669EF` @ `0x2000FFFC` |

---

<details>
<summary>LLM Reference — DK6064 Hardware, Netmap & Measured PCB Facts</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### Silicon & Protection (`[VERIFIED]` SWD)
- **STM32F401RBT6**: `DBGMCU_IDCODE = 0x00016423`, `FLASH_SIZE (0x1FFF7A22) = 0x0100` (256 KB readable, Sector 5 blank), `FLASH_OPTCR = 0x0FFFAAED` (**RDP0**, no WRP). Rear view: Pin 1 dot top-right below 16 MHz HSE crystal (180° rotated); CCW `1–16` top R->L, `17–32` left T->B, `33–48` bottom L->R, `49–64` right B->T.
- **Stock STM32 clocks**: `16 MHz` HSE -> `PLLM=16, PLLN=192, PLLP=4, PLLQ=4` -> `48 MHz` SYSCLK/USB/APB2, `24 MHz` APB1.
- **Raytac `MDBT40-P` (`U3`)**: `nRF51822-QFAA`, `DPIDR = 0x0BB11477`, `UICR.RBPCONF = 0xFFFFFFFF` (unlocked), `FICR.CONFIGID = 0xFFFF0084`, 256 KB Flash, `UICR` blank. Stock MBR + `S130 v2.0.1` (`FWID = 0x0087`) byte-identical to MTKB60BLE. Stock app `0x1B000..0x2646C`; stock data pages `0x32800..0x33FFF`, `0x3D800..0x3E3FF`, `0x3F800..0x3FBFF`.

### Verified Inter-Chip Netmap (`[VERIFIED]` SWD pull-up/down test)
| nRF51 Pin | STM32 Pin | Function | Stock `PIN_CNF` |
| --- | --- | --- | --- |
| `P0.00` + `P0.01` | `PA15` | Joined `WK_PIN` + `LCTRL` LED net (`<= ~20 ohm` link `Inference`) | `0x0C` (pull-up) / `0x03` (out LOW) |
| `P0.09` | `PA9` | UART RX (`PSELRXD = 9`, from STM32 TX) | `0x00` input, no pull |
| `P0.11` | `PA10` | UART TX (`PSELTXD = 11`, to STM32 RX) | `0x03` output |
| `P0.18..P0.21` | None | Unused SDK defaults (`Inference`) | `0x3000C` |
| All other pins | None | Unconnected to STM32 | `0x02` disconnected |

- **Stock `WK_PIN` electrical bugs**: stock nRF51 drives `P0.01` LOW (fighting `PA15` HIGH) and enables `P0.00` pull-up (`~250 µA` fight when `PA15` LOW). Custom nRF51 leaves `P0.01` disconnected (`BOARD_NRF_LED = 0`) and `P0.00` `NOPULL`.
- **`LCTRL` LED on `WK_PIN` `[VERIFIED]`**: weak pull-up settles at `1.74..1.98 V` (LED + `~1 kΩ` to GND -> `~1.4 mA` when `PA15` HIGH `Inference`). Because holding `PA15` HIGH burns `~1.4 mA`, custom DK6064 uses **pulse-wake (`BOARD_WK_PULSE = 1`)** + UART sleep frame `FD 12 5A A5 FF`.
- **LEDs**: `PC3` ESC and `PB5` Caps are active-LOW to `3V3`; `PB7` has no LED.
- **Matrix / Debounce `[VERIFIED]`**: touching the floating metal switch plate causes brief column pulses that trigger ghost keys under eager debounce (`debounce_flags = 1`) and are completely rejected by symmetric `5 ms` debounce (`debounce_flags = 0`, default).
- **Spare ADC / GPIO scan (`VDD 3.34 V`)**: `PA0, PA6, PC0..PC2` read `~0.05 V` (no divider); `PB0` reads `3.34 V` under pull-up and pull-down (external source `Unknown`, battery divider not ruled out).
- **Stock STM32 scan `[VERIFIED]`**: QMK/ChibiOS untimed loop ~`3.8 kHz` (`262..291 µs` @ 48 MHz, `30 µs` row settle, `5 ms` whole-matrix debounce); no STM32 ADC/I2C/SPI peripherals used.
- **7-pin expansion footprint**: `~1.0 mm` pitch (`~8.7 mm` mounting span, `JST SH` 7-pin class `Inference`); `PA9`/`PA10` have no hardware I2C/SPI/ADC on STM32F401.

### Open Hardware Unknowns
1. External source holding `PB0` at/above `VDD` (`Unknown`).
2. Isolated board quiescent current (`Iq` of LDO, charger, divider) and battery PCM verification (`Unknown`).

</details>
