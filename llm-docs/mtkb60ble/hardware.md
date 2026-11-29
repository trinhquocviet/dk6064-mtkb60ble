# MTKB60BLE — Hardware & Protocol Map

Status tags: **[VERIFIED]**, **[UNVERIFIED]**, **Unknown**, **Inference**.

## 1. Silicon & Clocks
- **Main MCU**: STMicroelectronics `STM32F401RBT6` [VERIFIED from photo], **256 KB physical flash verified** in PlumBootloader sector table (`0x08000000..0x0803FFFF`: Sectors 0–3 `16 KB`, Sector 4 `64 KB`, Sector 5 `128 KB`, plus table entries up to 1 MB) and stock app size (`71,168 B` spanning Sector 4 + `5,632 B` into Sector 5) [VERIFIED from `CURRENT.UF2`].
  - Core: Arm Cortex-M4F, max 84 MHz, LQFP-64, 64 KB RAM (`0x20000000..0x2000FFFF`), USB 2.0 FS.
  - **HSE**: **16 MHz** crystal on `PH0/PH1` [VERIFIED]: PlumBootloader `PLLM=16, PLLN=144, PLLP=2, PLLQ=3` -> 72 MHz SYSCLK / 48 MHz USB; stock ChibiOS/QMK app `RCC->PLLCFGR=0x05411E08` (`PLLM=8, PLLN=120, PLLP=4, PLLQ=5`) -> **60 MHz SYSCLK/APB2 / 48 MHz USB**.
  - **LSE**: **Never enable LSE** — `PC14` is matrix column `c1` [VERIFIED]. Use LSI (~32 kHz) for RTC.
  - **USB OTG_FS**: `PA11`/`PA12` AF10, `GCCFG = 0x00210000` (`PWRDWN | NOVBUSSENS`, since `PA9` is `USART1_TX`) [VERIFIED at `0x0801D766`].
- **BLE Sub-Board**: Labelled `"TNT-BT M V2"` (maker Unknown)
  - SoC: Nordic `nRF51822-QFAA` (revision marking `QFAAH2`) [VERIFIED], QFN48, 256 KB Flash / 16 KB RAM. **Do not erase/DFU (`RADIO_DFU` = `0x0E` / `0x7E05`).**
- **Still Unknown (need physical probe / hardware check)**:
  - Battery connector part/polarity, SWD pad testpoints, board-level `nRF51822` readback protection, `2.4 GHz` dongle pairing/protocol details, physical switch wiring at `(0,13)` vs `(0,14)` Backspace (stock ROM had `(0,14)`, live EEPROM had `(0,13)`).
- **Physically confirmed on hardware (`2026-11-27`)**:
  - **No WS2812 RGB LEDs populated on `PA7`** (matches stock `has_rgb()=0`) -> sweep `PA7` to Analog.
  - **3 discrete LEDs** [VERIFIED LED blink test 2026-11-28, CLI `led-test`]: **ESC = `PC11`**, **Caps Lock = `PB8`** (STM32, active LOW; Caps lights only while Caps is on); **LCTRL LED = driven by the nRF51822 module** (blinks while advertising, also with stock FW in USB mode). **`PA8` drives no visible LED.**
  - **Reset pad present** [VERIFIED 2026-11-28]: NRST double-tap (100 ms) -> PlumBootloader works even with a broken app.

## 2. Memory Map & PlumBootloader (`[VERIFIED]` from `CURRENT.UF2`)
- **Backup source**: `temp/mtkb60ble-backup/CURRENT.UF2` (`524,288 B`, 1024 blocks; checksum in local `temp/private/`).
- **Flash layout (`0x08000000..0x0803FFFF`)**:
  - `0x08000000..0x080068FF` (`26,880 B`, Sectors 0–2 reserved `0x0000..0xBFFF`): **Plum UF2 Bootloader 0.0.1** (`LG Studio PlumBootloader`, USB `239A:005D`, serial `2022123456`, volume `STM32F4Plum`, CherryUSB + FAT16).
  - `0x0800C000..0x0800FFFF` (Sector 3, 16 KB): QMK wear-levelled EEPROM (`0x00C000..0x00C600` and `0x00C800..0x00C900` populated in backup).
  - `0x08010000..0x0803FFFF` (Sectors 4–5, **192 KB max app slot**): Stock QMK/ChibiOS Vial v6 app occupies `0x08010000..0x080215FF` (`71,168 B`, `SP=0x20000400`, `Reset=0x080102FD`, `VTOR=0x08010000`).
- **PlumBootloader UF2 & Entry Mechanics (`0x08004328..0x08004B94`)**:
  - `uf2_write_block` (`0x080047A8`): accepts only `flags & ~0x1FFE == 0x2000` and **`familyID == 0xABCDF401`**.
  - `board_flash_write` (`0x080048FC`): silently ignores any block with `targetAddr <= 0x0800FFFF` (protects bootloader + Sector 3 NV!).
  - **CRITICAL RESTORE RULE**: `CURRENT.UF2` readback encodes relative offsets `0x00000000..0x0003FF00`, so dropping raw `CURRENT.UF2` onto `STM32F4Plum` is a **no-op**. Always use `temp/mtkb60ble-backup/stock_app_restore.uf2` (rebased to `0x08010000..0x08021500`, 278 blocks, `0xABCDF401`; checksum in local `temp/private/`).
  - **RAM magic at `0x2000FC00`**:
    - `0xC220B134` + `NVIC_SystemReset()`: enter UF2 bootloader (`0x0801F358` -> `0x08004334`).
    - `0xC903A520`: skip timeout and jump straight to app `0x08010000` (`0x0800432E`).
    - `0xF01669EF` / `0xF02669EF` (100 ms window): double-tap NRST enters bootloader (`0x08004B50`).
    - **Auto-timeout**: `60,000 × 1 ms = 60 s` resets back to app (`0x0800438A`, `0x080043C6`).
    - **RAM constraint**: custom firmware initial SP & stack MUST stay `<= 0x2000FBF0` (preserve `0x2000FC00`).
    - **Handover state**: PlumBootloader jumps to `0x08010000` (`0x08004A18`) leaving 72 MHz PLL, SysTick, NVIC, and CherryUSB unreset -> custom app must clear `SysTick`, `SCB->ICSR` (`PENDSTCLR | PENDSVCLR`), `NVIC->ICER/ICPR`, reset `OTG_FS` (`RCC->AHB2RSTR`), and explicitly call `__enable_irq()` after clock/VTOR/SysTick setup.

## 3. Verified Pinout

| Function | MTKB60BLE (`[VERIFIED]`) | Config / Behaviour |
| --- | --- | --- |
| Matrix size / diode | `5 × 15`, `COL2ROW` | Row driven LOW, cols input pull-up (pressed = LOW); STOP wake: cols HIGH, rows pull-down + EXTI1..5 rising (`0x0801F264`) |
| Rows `r0..r4` (5) | **`PA1, PA2, PA3, PA4, PA5`** | EXTI lines 1, 2, 3, 4, 5 |
| Cols `c0..c14` (15) | **`PC13, PC14, PB4, PB9, PC7, PC8, PB15, PB14, PB6, PC4, PC5, PB1, PB2, PB10, PC6`** | 15 pins in `.data` `0x080212A0` |
| `USART1` (to nRF) | **`PA9` TX, `PA10` RX** | AF7, **115200 8N1** (`0x08011F40`, `0x0801ED5A`) |
| `WK_PIN` (radio wake) | **`PA15`** | Push-pull: HIGH = awake, LOW = radio sleep (`0x0801208C`/`0x0801209C`) |
| VBUS detect | **`PC10`** | Input pull-down (`0x080120D4`/`0x080120E4`/`0x08012104`), HIGH = USB; shares `EXTI10` with `PA10` UART RX (custom FW: Light STOP `PA10` RX + 2 s RTC `PC10` poll; Deep/Soft-Lock `PC10` EXTI10 rising) |
| Mode LED (USB/BLE) | **`PA8`** (no visible LED on PCB [VERIFIED 2026-11-28]) | Active **LOW** (`0` in USB mode, `1` in BLE/sleep; `0x08012050`/`0x08012254`) |
| Power / Awake LED | **`PC11`** = **ESC LED** [VERIFIED] | Active **LOW** (`0` awake, `1` in sleep; `0x0801205C`/`0x08012068`) |
| Caps Lock LED | **`PB8`** = **Caps LED** [VERIFIED] | Active **LOW** (`0` on, `1` off; `0x08012074`/`0x08012080`, init HIGH `0x0801228C`) |
| Battery ADC | **`PB0`** (`ADC1_IN8`) — **hard-tied to GND, unusable** [VERIFIED 2026-11-28] | Analog in (`0x080120CC`, `0x0801E588` -> ch 8); stock `adc_max=3997` (4.20 V), `adc_min=3140` (3.30 V), pct `5..100` (`0x0801E778`, 0 refs to `VREFINT_CAL`); custom FW adds `ADC1_IN17` `VREFINT_CAL @ 0x1FFF7A2A` VDDA compensation & clears `TSVREFE` after burst |
| WS2812 RGB data | **`PA7`** (`TIM3_CH2` AF2 + `DMA1_Stream5`) | `0x080184E4`: 64 LEDs DMA driver; **stock FW sets `has_rgb()=0` (`0x08012044`) and no power-gate GPIO** |
| Unused `PC9` | `PC9` (`OUTPUT_OD` HIGH once at `0x08012286`) | Initialized once, never toggled |

## 4. USB, Vial & UART Protocols (`[VERIFIED]`)
- **Live USB**: VID `0x1915`, PID `0x520B` (`bcdDevice=0x0100`), `"MTKB"` / `"60%BLE"` / `"vial:f64c2b3c"`. IF0 Shared (`6KRO` KB ID1 + Sys ID3 + Cons ID4, or NKRO in USB mode), IF1 Vial Raw (`0xFF60:0x0061`), IF2 Console (`0xFF31:0x0074`, ChibiOS debug prints at runtime).
- **Vial**: VIA `0x0009`, Vial protocol **6** (`0x080200ED` `920 B` XZ blob -> `BLE60` `5×15`, UID `6cd9a65ae8a37a8b`, JSON VID/PID `5525:6054`, `layout_options=0x00000008`, `unlocked=1`). Custom keycodes `0x7E00..0x7E07`: `BLE_1`, `BLE_2`, `BLE_3`, `BLE2.4G `, `BLE_DEL`, **`RADIO_DFU` (`0x7E05` — DANGER)**, `LOCK_KB`, `RGB_BAT`. Layer 1: `(4,9)=MO(1)`, `(2,0)=LT(1,CAPS)/LOCK_KB`, `(1,0)=BLE_DEL`, `(1,7..10)=2.4G/BLE1..3`, `(3,0)=RADIO_DFU`, `(3,2)=RGB_BAT`, `(3,11)=QK_BOOT`.
- **USB backup**: Full EEPROM/keymap/macros/dynamic/QMK-settings/RGB dump in `temp/mtkb60ble-backup/` (via `scripts/mtkb60ble/mtkb60ble_backup.py`). Stock FW ignores `VIA 0x0B` (`0xFF`) and has no `0xFD` vendor HID.
- **UART to nRF51822 (`USART1`, `115200 8N1`)** — `0xFD … 0xFF` framing ([shared frames](../platform.md)):
  - Keyboard: `FD 00 mods 00 k0..k5 FF` (`0x0801EE64`, forces 6KRO over BLE)
  - Consumer: `FD 0B lo hi FF` (`0x0801EDB4`)
  - System: `FD 0C lo hi FF` (`0x0801EDC0`)
  - Action (`0x0801213C`): `FD <cmd> 01×8 FF` — `04` unpair (`BLE_DEL`), `07` BLE1, `08` BLE2, `09` BLE3, `0A` 2.4G, `0E` `RADIO_DFU` (**do not implement/send**)
  - **Battery (`0x0801EF10`)**: `FD 0D <percent> 00 FF` (STM32 -> nRF51822 battery %)
  - RX (`nRF -> STM32`, `0x0801F4E8`): `FD <flag> <state> FF` (`flag==1` Caps Lock LED `0/1`; `flag==2` BLE channel hint/blinky; `flag==3` Caps+channel blinky).

- **Identity** [VERIFIED stock UF2 2026-11-28]: custom FW keeps stock VID/PID, `bcdDevice 0x0100` and strings; only the Vial UID differs.

## 5. Stock Power & Behaviour Bugs (from `0x0801E89C..0x0801F440`)
- **Slow wake timeout**: Stock runs HSE 16 MHz -> 60 MHz PLL continuously for **8 s** after any activity, or **60 s** if Caps Lock is on (`0x0801EA68`), draining battery rapidly during bursts of typing.
- **STOP mode inefficiency**: Enters STOP (`0x0801F054`) with `LPDS` + `CWUF` + `CSBF` (`PWR_CR |= 0x0D`), but does **not** set `FPDS` (`PWR_CR.bit9`, flash power-down), does **not** run at 16 MHz HSI VOS3 in Run, leaves `GPIO` pull-ups active instead of Analog sweep (`gpio.c`), and has no 300 s RTC Deep Sleep / Soft-Lock tier.
- **nRF wake pin**: Drops `PA15` (`WK_PIN`) LOW on 8 s sleep (`0x0801F0E0`) and raises `PA15` HIGH on wake (`0x0801EFEA`).

## 6. PlumBootloader Source Audit (`temp/PlumBL/`, 2026-11-28)
Source = github `HaiMianBBao/PlumBL` (third-party source, read-only review). Cross-checked vs board binary `temp/mtkb60ble-backup/stock_plum_current.bin`.
- **Boot flow** (`src/core/lgk_boot_core.c`) [VERIFIED source]: power-on -> `HAL_Init` + 72 MHz -> double-tap window (`DBRST_TAP_DELAY` 100 ms, magic `0xF01669EF` in `_sstack[0]` = `0x2000FC00`) -> `lgk_boot_app_is_vaild()` -> `flag=0xC903A520` + `lgk_boot_sys_reset()` (RCC deinit, SysTick off, NVIC ICER) + `NVIC_SystemReset()` -> next boot jumps to app at top of `lgk_boot_main()` **before any init**. => App starts in reset state (HSI, PRIMASK=0, no USB). Custom `SystemInit()` cleanup is harmless but not required.
- **App valid check** = only `(SP & 0xFF000003) == 0x20000000` and `0x08010000 <= Reset <= 0x08050000`. No CRC/size check.
- **Flash complete** = 1 s with no MSC writes (`COMPLETE_DELAY 1000`), NOT `numWritten == numBlocks`. Partial copy + valid vector table => jumps into half-written app.
- **Force-update mode**: app invalid => bootloader stays forever (no 60 s timeout). Entered via magic `0xC220B134`: 60 s idle timeout -> reset -> app.
- **`board_flash_write`** [VERIFIED board disasm `0x080048FC`]: `addr <= 0x0800FFFF` ignored; **skips block if `memcmp(data, flash) == 0`**; else `flash_write` -> `flash_erase()` erases the whole sector on its first *non-skipped* write in this session (`erased_sectors[]`).
  - **BUG (consequence)**: re-flashing an image whose leading blocks equal current flash => those blocks are skipped, then the first differing block erases the whole sector => leading blocks (vector table) become `0xFF`. Sector 4 only (app <= 64 KB): fail-safe (SP invalid -> force-update, copy again fixes). App crossing into Sector 5: start of Sector 5 silently erased => valid-looking but corrupt app.
- **`uf2_write_block`** [VERIFIED board disasm `0x080047A8`]: checks magic/flags + family `0xABCDF401`; `payloadSize` and `targetAddr` alignment NOT checked (small payload blocks accepted per code; untested on HW).
- **Recovery without a working app**: only NRST double-tap (100 ms window) or SWD (`PA13/PA14`). Power-cycle does not help (magic in RAM). NRST reset pad present [VERIFIED 2026-11-28]; SWD pads Unknown.
- **Battery sense (2026-11-28)**: stock calls `analogReadPin(PAL_LINE(GPIOB,0))` (`0x080120CC` -> `0x40020400`) => PB0 is the stock battery pin [VERIFIED disasm]. On hardware with a 1800 mAh LiPo at 3.68 V (multimeter): analog reads float `8..2308`; with internal PU or PD both read ~`880` (~0.71 V) => no clean divider on PB0. **Refined probe (PB0 only, no VREFINT first): ~0 V in analog, with internal pull-up and pull-down => PB0 hard-tied to GND, no battery divider populated** [VERIFIED 2026-11-28]; earlier 8..2308 values were sampling artefacts after VREFINT. Charger IC on PCB: TP4056 [VERIFIED inspection]. Stock battery % observed as unreliable. Stock reads `GPIOC IDR bit 11` (`PC11`) at `0x080120F4` only for a debug print `"power_led_status is %d"` (`0x0801EA22`) => PC11 is the stock power-LED output, NOT a charger status input. No stock code reads TP4056 CHRG/STDBY => charge status not wired to STM32 [Inference from disasm]; stock strings: `" battery value is %x "`.
- **Transport / WK_PIN (2026-11-28)** [VERIFIED stock disasm `0x0801E8F4`]: stock "Mode to USB!!!" -> `PA15` LOW (`0x0801208C`, BSRRH), "Mode to BLE!!!" -> `PA15` HIGH (`0x0801209C`). Custom FW does the same. With `PA15` LOW the nRF51822 still advertises (LCTRL LED blinks, Mac can see/connect "BLE2") on both stock and custom FW => **nRF51822 sleeps only on a `PA15` HIGH->LOW edge** [VERIFIED hardware 2026-11-28: after MODE BLE->USB and in Soft-Lock the LCTRL LED stops; at boot with `PA15` already LOW it keeps advertising, stock too]. Custom FW pulses `PA15` HIGH 50 ms -> LOW at USB boot (`NRF_WK_SLEEP_PULSE_MS`). Still no UART "radio off" command; no UART "radio off" command is known (only `04` unpair, `07..09`, `0A`, forbidden `0E`). Custom FW never forwards keys over UART while USB is active.
- **Cross-unit check (2026-11-28)** [VERIFIED]: a second unit's pre-flash dump had bootloader `0x08000000..0x0800BFFF` and stock app `0x08010000..` byte-identical to the first => one repacked stock app image restores any unit of this revision. Sector 3 (user keymap) differs per unit: back it up separately. Custom FW (26,920 B, 106 blocks) verified: Vial proto 6, USB 48 MHz, VDDA 3304 mV, 0 faults.
