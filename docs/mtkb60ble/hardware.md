# MTKB60BLE Hardware

MTKB60BLE pairs an `STM32F401RBT6` main MCU with a `"TNT-BT M V2"` wireless module (`nRF51822-QFAA`).

```mermaid
flowchart LR
    KBD["5x15 COL2ROW Matrix<br/>PA1..PA5 / 15 Cols"] --> STM["STM32F401RBT6<br/>LQFP-64, 64 KB RAM"]
    USB["USB-C (PA11/PA12)<br/>VBUS PC10 (EXTI10)"] --> STM
    STM -->|"USART1 PA9/PA10 115200 8N1<br/>0xFD..0xFF frames"| NRF["TNT-BT M V2<br/>nRF51822-QFAA"]
    STM -->|"WK_PIN PA15 (HIGH=awake, LOW=sleep)"| NRF
    STM --> LED1["PC11 ESC LED / PB8 Caps LED"]
    NRF --> LED2["P0.01 LCTRL Advertising LED"]
```

## Silicon, Clocks & Memory Map

- **Main MCU**: `STM32F401RBT6` (Cortex-M4F, LQFP-64, 64 KB SRAM, 128 KB nominal Flash; `0x1FFF7A22` reports 256 KB; app strictly kept inside 64 KB Sector 4).
- **Clocks**: `16 MHz` HSE (`PH0/PH1`) -> `48 MHz` PLL (`VOS3`) on USB; `16 MHz` HSI (`VOS3`) on battery. **RTC uses LSI only** — never enable LSE (`PC14` is matrix column `c1`).
- **Wireless SoC**: `nRF51822-QFAA` (256 KB Flash / 16 KB RAM) running custom `S130 v2.0.1` BLE + 2.4 GHz firmware with 4 KB USB update loader.

| Region | Address Range | Size | Purpose |
| --- | --- | --- | --- |
| Sectors 0–2 | `0x08000000..0x0800BFFF` | 48 KB | **Plum UF2 Bootloader 0.0.1** (`239A:005D`, family `0xABCDF401`, protected) |
| Sector 3 | `0x0800C000..0x0800FFFF` | 16 KB | Wear-levelled NV settings & keymap |
| Sector 4 | `0x08010000..0x0801FFFF` | 64 KB | **Custom application slot** (`<= 64 KB` strict ceiling) |
| Sector 5 | `0x08020000..0x0803FFFF` | 128 KB | Untouched safe boundary |
| Bootloader RAM Magic | `0x2000FC00` | 4 B | `0xC220B134` (enter UF2), `0xC903A520` (boot app); keep `_estack <= 0x2000FBF0` |

## STM32F401RBT6 Pinout

| Signal | Pin(s) | Configuration |
| --- | --- | --- |
| Matrix rows `r0..r4` | `PA1, PA2, PA3, PA4, PA5` | `COL2ROW` drive LOW during scan; pull-down + `EXTI1..5` rising in STOP |
| Matrix cols `c0..c14` | `PC13, PC14, PB4, PB9, PC7, PC8, PB15, PB14, PB6, PC4, PC5, PB1, PB2, PB10, PC6` | Input pull-up during scan; driven HIGH during STOP wake |
| `USART1` TX / RX | `PA9` / `PA10` | AF7, `115200 8N1` (`PA10` shares `EXTI10` with `PC10`) |
| `WK_PIN` | `PA15` | Output push-pull: HIGH awake, LOW sleeps `nRF51822` |
| `VBUS` detect | `PC10` | Input pull-down (`HIGH` = USB attached); shares `EXTI10` with `PA10` |
| USB FS D- / D+ | `PA11` / `PA12` | AF10 (`OTG_FS->GCCFG = PWRDWN \| NOVBUSSENS`) |
| ESC / Caps LEDs | `PC11` / `PB8` | Active LOW discrete LEDs |
| Unused pins | `PA7`, `PA8`, `PC9`, `PD2` | `Analog` mode to eliminate leakage |
| Battery ADC | `PB0` (`ADC1_IN8`) | Hard-tied to GND on PCB; firmware monitors `VDDA` via `ADC1_IN17` (`VREFINT`) |

## Debug, Reset & Battery Pads

![MTKB60BLE reset, battery and SWD pads](./assets/gpio-reset-pads.svg)

Top-down view: square pad on the left, numbered `1..4` left to right.

| Cluster | Square pad | Round pads |
| --- | --- | --- |
| Reset (2 pads) | `GND` | `NRST` |
| STM32 SWD | `1` = `GND` | `2` = `3V3`, `3` = `SWDIO` (`PA13`), `4` = `SWCLK` (`PA14`) |
| nRF51 SWD (`TNT-BT`) | `1` = `GND` | `2` = `3V3`, `3` = `SWDIO / nRESET` (pin 23), `4` = `SWDCLK` (pin 24) |
| Battery (2 pads, vertical) | Bottom = **`Batt +`** | Top = **`Batt -`** |

> [!CAUTION]
> - The battery square pad is **positive (`Batt +`)**, opposite to all other square pads (`GND`) on this board.
> - **3.6 V max** on both chips. Never connect `5 V` (`VIN`) and never connect a probe's `3V3` while battery or USB-C is attached.
> - Probe one MCU at a time with `< 15 cm` leads. Disconnect any separate `NRST` line before probing `nRF51822` (pin 23 is shared `SWDIO/nRESET`).
> - Never mass-erase `nRF51822` or send UART `0x0E` (`RADIO_DFU`).

---

<details>
<summary>LLM Reference — MTKB60BLE Hardware, Pinout, Bootloader & SWD Facts</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### Silicon & Clocks
- **Main MCU**: `STM32F401RBT6` `[VERIFIED]`, Cortex-M4F, LQFP-64, 64 KB SRAM (`0x20000000..0x2000FFFF`), 128 KB nominal Flash; `0x1FFF7A22 = 0x0100` (256 KB readable, `DBGMCU_IDCODE = 0x00016423`, `FLASH_OPTCR = 0x0FFFAAED` = RDP0, no WRP) `[VERIFIED]`.
- **USB Clock**: `16 MHz` HSE (`PH0/PH1`) `[VERIFIED]` -> `PLLM=8, PLLN=96, PLLP=4, PLLQ=4` (`2 MHz` VCO_IN, `192 MHz` VCO -> `48 MHz` SYSCLK/USB/APB2, `24 MHz` APB1, `VOS3`, `1 WS` Flash; `uart_ble_set_pclk(48 MHz)`).
- **Battery Clock**: `16 MHz` HSI `VOS3`, `0 WS`, HSE/PLL/USB off (`PH0/PH1` analog), `uart_ble_set_pclk(16 MHz)`.
- **LSE**: **NEVER enable LSE** (`PC14 = c1`) `[VERIFIED]`. RTC uses LSI (~32 kHz).
- **USB OTG_FS**: `PA11/PA12` AF10, `GCCFG = 0x00210000` (`PWRDWN | NOVBUSSENS`).
- **Radio Module**: `"TNT-BT M V2"` carrying `nRF51822-QFAA` (QFN-48, rev 3, 256 KB Flash / 16 KB RAM) `[VERIFIED]`.
  - SWD identity `[VERIFIED]`: `DPIDR = 0x0BB11477` (`Cortex-M0 r0p0`), `UICR.RBPCONF = 0xFFFFFFFF` (unlocked), `FICR.CODEPAGESIZE = 0x400`, `FICR.CODESIZE = 0x100`, `FICR.CONFIGID = 0xFFFF00D1`.
  - Flash layout: MBR `0x00000..0x00FFF`, `S130 v2.0.1` (`FWID=0x0087`) `0x01000..0x1AFFF`, loader `0x1B000..0x1BFFF`, app `0x1C000..0x3BBFF`, record `0x3BC00..0x3BFFF`, BLE bonds `0x3C000..0x3CFFF`, RF24 bonds `0x3D000..0x3DFFF`.
  - Radio pins `[VERIFIED]`: `P0.00` = `WK_PIN` (from STM32 `PA15`, must be `NOPULL` awake), `P0.01` = `LCTRL` LED (active HIGH), `P0.09` = `UART0_TXD` (-> STM32 `PA10`), `P0.11` = `UART0_RXD` (<- STM32 `PA9`, `NOPULL`); `LFCLK` = internal RC (`rc_ctiv=16`, `rc_temp_ctiv=2`), `DCDCEN = 0`.

### Pinout & Matrix Notes
- **Space positions `[VERIFIED]`**: `(4,3)`, `(4,7)`, `(4,8)` (factory layout); `(4,6)` is unwired. Soft-Lock unlock (`Space + U`) accepts any of the three.
- **Unused pins**: `PA7` (RGB unpopulated), `PA8` (Mode LED unpopulated), `PC9`, `PD2` -> `Analog`.
- **Battery sense**: `PB0` (`ADC1_IN8`) hard-tied to GND `[VERIFIED]`; use `ADC1_IN17` (`VREFINT_CAL @ 0x1FFF7A2A`).

### Plum UF2 Bootloader (`[VERIFIED]`)
- `0x08000000..0x0800BFFF` (Sectors 0–2): Plum UF2 `0.0.1` (`239A:005D`, volume `STM32F4Plum`, family `0xABCDF401`). Ignores writes `<= 0x0800FFFF`.
- Sector 3 (`0x0800C000..0x0800FFFF`, `16 KB`): NV v5 EEPROM (`12 x 1280 B`).
- Sector 4 (`0x08010000..0x0801FFFF`, `64 KB`): custom app ceiling (`<= 64 KB`; crossing into Sector 5 risks corruption on re-flash).
- RAM magic `@ 0x2000FC00`: `0xC220B134` enter UF2 (`60 s` idle timeout), `0xC903A520` boot app, `0xF01669EF` / `0xF02669EF` double-tap NRST (`100 ms` window). Keep `_estack <= 0x2000FBF0`.
- `CURRENT.UF2`: `1024 x 256 B` blocks with relative `targetAddr` (`0x0..0x3FF00`); copying raw `CURRENT.UF2` back is a no-op -> use repacked `stock_app_restore.uf2`.

### Debug Headers (`[VERIFIED]`)
| Header | Pad 1 (square) | Pad 2 | Pad 3 | Pad 4 |
| --- | --- | --- | --- | --- |
| STM32 SWD (center PCB) | `GND` (`VSS` pin 47) | `3V3` (`VDD` pin 48) | `SWDIO` (`PA13` pin 46) | `SWCLK` (`PA14` pin 49) |
| nRF51 SWD (left PCB) | `GND` (`VSS` pin 13) | `3V3` (`VDD` pin 1/12) | `SWDIO/nRESET` (pin 23) | `SWDCLK` (pin 24) |

- Reset header (2-pin, below `16 MHz` crystal): square = `GND`, round = `NRST` (pin 7).
- Battery JST (3-pin): square = `B+`, round = `GND`, third pin `ACC` = `[UNVERIFIED]`.
- Tested probes: CMSIS-DAP (e.g. RP2040 `debugprobe` + OpenOCD 0.12: `2000 kHz` STM32, `250 kHz` nRF51 — must set `adapter speed` after `target/nrf51.cfg`, `>= 125 kHz` DIF floor) and Black Magic Probe (requires `set mem inaccessible-by-default off` for peripheral reads).

### Open Hardware Unknowns
1. Isolated PCB quiescent current (`Iq` of 3.3 V LDO + `TP4056`) and exact LDO part number (`Unknown`).
2. Battery connector `ACC` pin function (`[UNVERIFIED]`).
3. Physical switch position of 2u Backspace `(0,13)` vs `(0,14)` (`Unknown`).

</details>
