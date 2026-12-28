# Shared Platform

Both keyboards in this repository share the same dual-chip architecture and core firmware.

```mermaid
flowchart LR
  Matrix["5x15 Key Matrix"] --> STM32["STM32F401RBT6<br/>Scan · Keymap · USB HID · Vial · Power"]
  STM32 -->|USB FS 1000 Hz| HostUSB["Host (Wired)"]
  STM32 -->|"USART1 115200 8N1 (0xFD..0xFF)<br/>+ PA15 Wake Pin"| NRF["nRF51822<br/>BLE 3 Hosts · 2.4 GHz"]
  NRF -->|BLE / 2.4 GHz| HostWL["Host (Wireless)"]
```

| Chip | Role |
| --- | --- |
| `STM32F401RBT6` (Cortex-M4F, 64 KB RAM) | Matrix scan, keymap, USB HID, Vial/VIA, power management |
| `nRF51822` (Cortex-M0, BLE + 2.4 GHz) | Wireless HID, bonding, 2.4 GHz Unifying-compatible link |

Both chips run custom firmware while preserving the factory nRF51 MBR and `S130 v2.0.1` SoftDevice. The radio firmware is installed once over SWD with a 4 KB loader; subsequent radio updates run over USB ([loader](./common/codebase/nrf51/loader.md)).

## Board Comparison

> [!CAUTION]
> The two boards are **not** firmware-compatible. Never cross-flash STM32 or nRF51 images between them (`UART` TX/RX pins are swapped on the radio modules).

| Item | [DK6064](./dk6064/README.md) | [MTKB60BLE](./mtkb60ble/README.md) |
| --- | --- | --- |
| Radio module | Raytac `MDBT40-P` (`U3`) | `"TNT-BT M V2"` (`nRF51822-QFAA`) |
| Bootloader | TinyUF2 `0.8.0`, drive `BLADEFLY` | Plum UF2 `0.0.1`, drive `STM32F4Plum` |
| UF2 family | `0x57755A57` | `0xABCDF401` |
| Bootloader RAM magic | `0xF01669EF` @ `0x2000FFFC` | `0xC220B134` @ `0x2000FC00` |
| App flash ceiling | 64 KB (Sector 4) | 64 KB (Sector 4) |
| Matrix rows | `PA1, PA2, PA3, PA5, PA4` | `PA1, PA2, PA3, PA4, PA5` |
| USB VBUS detect | `PC14` (`EXTI14`) | `PC10` (`EXTI10`) |
| Caps Lock LED | `PB5` | `PB8` |
| Vial / VIA protocol | Vial 6 / VIA `0x0009` & `0x000D` | Vial 6 / VIA `0x0009` & `0x000D` |
| Stock backup guide | [legacy/dk6064](../legacy/dk6064/README.md) | [legacy/mtkb60ble](../legacy/mtkb60ble/README.md) |

## Safety Rules

- **3.6 V max** on both chips. Never apply `5 V`, and never connect a probe's `3V3` pin while USB-C or a battery is connected.
- **Never UART-DFU the nRF51822** (`0x0E` / `0x7E05` banned). Update over USB only via the built-in loader at `0x1B000`, or over SWD on `0x1B000..0x3BFFF` with a verified backup. Never erase `0x00000..0x1AFFF` or run full-chip `ERASEALL`.
- **Never regress STM32 RDP 1 -> 0** (mass-erases flash including bootloader) and never write `0x08000000..0x0800BFFF`.
- **Never enable LSE** (`PC14` is used by the matrix on MTKB60BLE and VBUS on DK6064). Use LSI.
- **Check battery polarity** with a multimeter before attaching any Li-Po pack.

## Low-Power Principles

- Enter STM32 `STOP` (`LPDS | FPDS | LPLVDS`) within `50 ms` of the last key; wake on matrix row EXTI lines.
- Run on internal `16 MHz` HSI (`VOS3`) on battery with HSE, PLL, and USB OTG powered off.
- Set unused pins to `Analog` mode.
- Put the nRF51 into `System OFF` after idle timeout (`300 s` default).

## Host Notes

- **macOS**: accept **"Allow accessory to connect?"** on first plug-in before HID interfaces become active. CLI tools require `pip3 install hidapi`.
- **Linux**: add a udev rule for `/dev/hidraw*` non-root access (see [DK6064 flashing](./dk6064/flashing.md#flash-on-linux)).

## Repository Layout

```text
firmware/
  third_party/         CMSIS, TinyUSB, nRF51 S130 + nrfx headers
  common/              shared stm32/, nrf51/, rf24/ code
  <board>/<unit>/      board-specific stm32/ and nrf51/ build units
scripts/               shared build tools + unified CLI (kbdctl.py + kbd/)
docs/                  human guides + collapsed LLM Reference blocks
legacy/                stock backup guides (binary images git-ignored)
```

Every build unit supports `make all test`, which runs `scripts/check_docs_sync.py` (zero comments, symbol sync, safety & privacy lint). Adding a board requires `firmware/<board>/<unit>/`, a `Board` entry in `scripts/kbd/boards.py`, and `docs/<board>/`.

---

<details>
<summary>LLM Reference — Shared Platform Facts</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### STM32F401RBT6 `[VERIFIED on both boards]`
- Cortex-M4F, max 84 MHz, 128 KB nominal Flash (Sectors 0–3 16 KB, Sector 4 64 KB, Sector 5 128 KB; flash-size reg `0x1FFF7A22 = 0x0100` reports 256 KB on tested units), 64 KB RAM, LQFP-64, USB 2.0 FS OTG (4 bidirectional EPs incl. EP0).
- Datasheet-class currents: Run 84 MHz `~21–32 mA`; 48 MHz HSE+PLL `~11–13 mA`; 16 MHz HSI VOS3 `~4–6 mA`; STOP (`LPDS | FPDS | LPLVDS`) `~10–15 µA` typ (up to `~42 µA`); Standby `~2.4 µA` (loses RAM -> unsuitable for matrix wake).
- STOP wake: EXTI0–15 (one line per pin index across ports via SYSCFG) + RTC wakeup (`EXTI22`, LSI clock only).
- `OTG_FS`: set `GCCFG.NOVBUSSENS = 1` (`PA9` is `USART1_TX`).
- RDP 1 -> 0 regression mass-erases flash including bootloader.

### nRF51822 `[VERIFIED on both boards]`
- Cortex-M0, 256 KB Flash / 16 KB RAM, BLE + 2.4 GHz. Preserves MBR (`0x00000..0x00FFF`) + `S130 v2.0.1` (`0x01000..0x1AFFF`, `FWID=0x0087`).
- Custom loader at `0x1B000..0x1BFFF` (4 KB), app at `0x1C000..0x3BBFF` (127 KB), image record at `0x3BC00..0x3BFFF` (1 KB), BLE bonds `0x3C000..0x3CFFF`, RF24 bonds `0x3D000..0x3DFFF`.
- SWD debug attach latches Debug Interface Mode until battery POR: System OFF is emulated and `PROTENSET` write protection is disabled. Always power-cycle after SWD before sleep/power tests.
- Control link: `USART1` (`PA9`/`PA10`) `115200 8N1` + `PA15` (`WK_PIN`).
- Connected-idle BLE current: est. `0.15–0.6 mA` depending on connection interval (`Inference`).

### Common UART Frames (`115200 8N1`, `0xFD ... 0xFF`)
| Direction | Frame | Wire Bytes |
| --- | --- | --- |
| STM32 -> nRF | Keyboard 6KRO | `FD 00 mods 00 k0..k5 FF` |
| STM32 -> nRF | Consumer | `FD 0B lo hi FF` |
| STM32 -> nRF | System | `FD 0C lo hi FF` |
| STM32 -> nRF | Battery % | `FD 0D pct 00 FF` |
| STM32 -> nRF | Action | `FD cmd 01×8 FF`: `04` unpair, `05` 2.4G mode, `07..09` BLE ch1..3, `0A` 2.4G, `10` query mode, `11` pair (`0E` banned) |
| STM32 -> nRF | Sleep (pulse boards) | `FD 12 5A A5 FF` |
| STM32 -> nRF | BLE name | `FD 13 <op:0=read,1=set> <name[16]> FF` |
| STM32 -> nRF | Radio loader ctrl | `FD 14 <op:0=info,1=loader,2=confirm> <op^0xA5> FF` |
| nRF -> STM32 | Caps LED | `FD 01 <01=on,02=off> FF` |
| nRF -> STM32 | Link ready hint | `FD 02 <ch> FF` |
| nRF -> STM32 | Mode reply | `FD 03 <0..2=BLE,3=2.4G,4=ESB> FF` |
| nRF -> STM32 | BLE name reply | `FD 04 <name[16]> FF` |
| nRF -> STM32 | Radio info | `FD 05 <board> <maj> <min> <pat> <state> FF` |

### Board Delta Matrix
| Item | DK6064 | MTKB60BLE |
| --- | --- | --- |
| Radio module | Raytac `MDBT40-P` (`U3`) | `"TNT-BT M V2"` (`nRF51822-QFAA`) |
| STM32 HSE / Radio XTAL | `16 MHz` (`PH0/PH1`) / `16 MHz` (`UICR.XTALFREQ=0xFF`) `[VERIFIED]` | `16 MHz` (`PH0/PH1`) / `16 MHz` (`UICR.XTALFREQ=0xFF`) `[VERIFIED]` |
| Radio 32 kHz / `FICR.CONFIGID` | Internal RC / `0xFFFF0084` | Internal RC / `0xFFFF00D1` |
| Radio UART (`TX` / `RX`) | `P0.11` / `P0.09` | `P0.09` / `P0.11` (swapped!) |
| `WK_PIN` mode | Pulse wake (`BOARD_WK_PULSE=1`) + `FD 12` sleep | Level (`BOARD_WK_PULSE=0`, HIGH awake, LOW sleep) |
| Bootloader / UF2 family | TinyUF2 `0.8.0` / `0x57755A57` | Plum UF2 `0.0.1` / `0xABCDF401` |
| RAM magic / `_estack` | `0xF01669EF` @ `0x2000FFFC` / `<= 0x2000FFF0` | `0xC220B134` @ `0x2000FC00` / `<= 0x2000FBF0` |
| Rows `r0..r4` | `PA1, PA2, PA3, PA5, PA4` | `PA1, PA2, PA3, PA4, PA5` (r3/r4 swapped) |
| VBUS detect | `PC14` (`EXTI14`, dedicated) | `PC10` (`EXTI10`, shared with `PA10` RX) |
| LEDs | `PC3` ESC, `PB5` Caps (active LOW); `LCTRL` on `PA15` | `PC11` ESC, `PB8` Caps (active LOW); `LCTRL` on nRF `P0.01` |
| USB VID:PID | `0x45D4:0x0111` | `0x1915:0x520B` |
| NV Sector 3 magic | `"DK62"` v5 (12 x 1280 B slots) | `"MT60"` v5 (12 x 1280 B slots) |

### Shared Code Inventory
- `firmware/third_party/`: CMSIS 5.9.0, ST device v2.6.9, TinyUSB 0.17.0 (+ `dcd_dwc2`), nrfx v2.0.0 MDK, S130 v2.0.1 headers.
- `firmware/common/stm32/`: shared `app/*`, `hal/*` (except board `bootloader.c`), `keyboard/*` (except `keymap_default.h`), `protocol/*`, `main.c`, `startup_stm32f401rb.c`, `board_common.h`, `tusb_config.h`.
- `firmware/common/nrf51/`: shared S130 BLE app, 4 KB USB loader (`loader/`), `nrf51822_s130_v2.ld`, `radio.mk`.
- `firmware/common/rf24/`: shared Unifying + legacy ESB core, runner, bare-metal nRF51 HAL.
- `scripts/`: `bin2uf2.py`, `stamp_image.py`, `gen_vial_def.py`, `radio_image.py`, `check_docs_sync.py`, `kbdctl.py` + `kbd/`.

### Host OS Notes
- **macOS**: accept "Allow accessory to connect" on first plug-in; `hidapi` may have stale initial reports -> open once, bounded drain, match echo byte.
- **Linux**: udev rule required for `/dev/hidraw*`; BlueZ headless pairing: `agent off` -> `agent NoInputNoOutput` -> `default-agent`, `trust` only after `pair`. Headless SSH UF2 mount: `sudo mount -o uid=$(id -u),gid=$(id -g) /dev/disk/by-label/<LABEL> /mnt/uf2`.

</details>
