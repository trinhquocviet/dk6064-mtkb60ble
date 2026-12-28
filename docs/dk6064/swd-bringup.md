# DK6064 SWD Bring-Up & Register Inspection

Non-destructive SWD wiring and connection guide for `STM32F401RBT6` and Raytac `MDBT40-P` (`U3`, `nRF51822-QFAA`).

> [!CAUTION]
> **Hard Electrical & Flash Rules**
> 1. **3.6 V max** on both chips; never connect `5 V` (`VIN`).
> 2. **Never connect probe `3V3`** while USB-C or a Li-Po battery is attached.
> 3. **Never wire a separate `NRST` line to `MDBT40-P`** — `nRF51822` Pin 23 multiplexes `SWDIO` and `nRESET`.
> 4. **Never regress STM32 `RDP 1 -> 0`** (destroys TinyUF2) and **never run `ERASEALL` on `MDBT40-P`** without a verified local 256 KB dump.

## Verified Protection Status

| Chip | Protection | Readback |
| --- | --- | --- |
| `STM32F401RBT6` | `RDP0` (`0xAA`, unlocked) | Full Flash & TinyUF2 bootloader (`48 KB`) readable |
| `nRF51822-QFAA` (`MDBT40-P`) | `RBPCONF = 0xFFFFFFFF` (unlocked) | Full `256 KB` Flash, `UICR`, `FICR`, and registers readable |

## SWD Wiring Matrix

> [!NOTE]
> Reading/flashing over SWD requires a **3.3 V GPIO / SWD reader/programmer** (`SWDIO`, `SWCLK`, `GND`). You do **not** need Farpatch or a specific debug probe — any 3.3 V SWD-capable adapter works (ST-Link V2, DAPLink / CMSIS-DAP, J-Link, Raspberry Pi / Linux SBC GPIO with OpenOCD `linuxgpiod`/`sysfsgpio`, FT232H, RP2040, or Black Magic Probe).

Header locations: [hardware.md](./hardware.md#debug--reset-headers). Keep SWD leads `< 15 cm` and probe one target at a time.

| Header Pin (rear view, R->L from square) | ST-Link / DAPLink | RP2040 `debugprobe` | ESP32 BMP | Note |
| --- | --- | --- | --- | --- |
| **Pin 1 (`GND`, square)** | `GND` | `GND` | `GND` | Mandatory common ground |
| **Pin 2 (`3V3`)** | Unconnected | Unconnected | Unconnected | Connect **only** when both USB-C and battery are disconnected |
| **Pin 3 (`SWDIO`)** | `SWDIO` | `GPIO3` | `GPIO27` | Shared `SWDIO/nRESET` on nRF51 |
| **Pin 4 (`SWCLK`)** | `SWCLK` | `GPIO2` | `GPIO14` | STM32: `2000 kHz`; nRF51: `250 kHz` (`>= 125 kHz` DIF floor) |
| **STM32 2-Pad Round (`NRST`)** | `RST` (optional) | `RESET` (optional) | `GPIO13` (optional) | STM32 only; leave off during hot-attach |

## Connecting Without Reset (Hot-Attach)

1. Remove the probe's `3V3` wire and power DK6064 via USB-C (or battery).
2. Connect `GND`, `SWDIO`, and `SWCLK` to one header.
3. Attach with OpenOCD `0.12` (CMSIS-DAP / ST-Link) or Black Magic Probe GDB:
   - **STM32 (OpenOCD)**:
     ```bash
     openocd -f interface/cmsis-dap.cfg -c "transport select swd" -f target/stm32f4x.cfg -c "adapter speed 2000"
     ```
   - **nRF51822 (OpenOCD)** (`adapter speed` **must** follow `target/nrf51.cfg`):
     ```bash
     openocd -f interface/cmsis-dap.cfg -c "transport select swd" -f target/nrf51.cfg -c "adapter speed 250"
     ```
   - **Black Magic Probe (GDB)**:
     ```gdb
     set mem inaccessible-by-default off
     target extended-remote <PROBE_HOST>:2022
     monitor swdp_scan
     attach 1
     ```
     If STM32 is asleep in STOP and plain scan fails, enable NRST connect (`monitor connect_rst enable`, `monitor swd_scan`, then `monitor reset`).
4. After any SWD session, detach the probe and disconnect the battery for `>= 5 s` before sleep or battery testing.

## Readout Protection Handling

| Chip | State | Action |
| --- | --- | --- |
| STM32 | `RDP0` (`0xAA`) | Back up flash locally before any write; registers readable |
| STM32 | `RDP1` (`!= 0xAA, 0xCC`) | **Do not downgrade to `RDP0`**; flash app via TinyUF2 (`ESC` + plug) |
| STM32 | `RDP2` (`0xCC`) | SWD permanently locked; use TinyUF2 |
| nRF51 | `RBPCONF PALL = 0xFF` | Unlocked; back up `256 KB` Flash + `UICR` + `FICR` before writing `0x1B000..0x3BFFF` |
| nRF51 | `RBPCONF PALL = 0x00` | Locked; **do not** run `ERASEALL` |

---

<details>
<summary>LLM Reference — DK6064 SWD Register Addresses & GDB Extraction Commands</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### STM32F401RBT6 Probe Addresses (RM0368) `[VERIFIED]`
- `FLASH_OPTCR`: `0x40023C14` (bits `[15:8]` RDP: `0xAA` = L0, `0xCC` = L2, else L1).
- `DBGMCU_IDCODE`: `0xE0042000` (`0x00016423`); `FLASH_SIZE`: `0x1FFF7A22` (`0x0100` = 256 KB); `VREFINT_CAL`: `0x1FFF7A2A`.
- `GPIOA..D` bases: `0x40020000`, `0x40020400`, `0x40020800`, `0x40020C00` (only `PD2` exists on LQFP-64).
  - Offsets: `MODER +0x00` (`00` In, `01` Out, `10` AF, `11` Analog), `OTYPER +0x04`, `OSPEEDR +0x08`, `PUPDR +0x0C` (`01` PU, `10` PD), `IDR +0x10`, `ODR +0x14`, `AFRL +0x20`, `AFRH +0x24`.
- BMP GDB requires `set mem inaccessible-by-default off` before reading peripheral/option addresses.
- NRST recovery on BMP: `monitor connect_rst enable` (not `connect_srst`) + `monitor swd_scan` + `monitor reset`.

### nRF51822 (`MDBT40-P`) Probe Addresses `[VERIFIED]`
- `FICR`: `CODEPAGESIZE = 0x10000010` (`0x400`), `CODESIZE = 0x10000014` (`0x100`), `CONFIGID = 0x1000005C` (`0xFFFF0084`).
- `UICR->RBPCONF`: `0x10001004` (`PALL` `[15:8]`: `0xFF` unlocked, `0x00` locked).
- `GPIO`: `OUT = 0x50000504`, `IN = 0x50000510`, `DIR = 0x50000514`, `PIN_CNF[0..30] = 0x50000700 + 4*n` (bit 0 DIR, bit 1 INPUT buf, `[3:2]` PULL `0=None,1=Down,3=Up`).
- `UART0`: `PSELRTS 0x40002508`, `PSELTXD 0x4000250C` (`11`), `PSELCTS 0x40002510`, `PSELRXD 0x40002514` (`9`).
- `SPI0` / `SPI1` `PSEL{SCK,MOSI,MISO}`: `0x40003508..10` / `0x40004508..10`.
- OpenOCD nRF51 DIF clock floor: `>= 125 kHz` -> always place `-c "adapter speed 250"` **after** `-f target/nrf51.cfg`.

### Non-Destructive Backup Slices
- STM32 bootloader + app (128 KB): `0x08000000..0x08020000` (256 KB if `0x1FFF7A22 == 0x0100`).
- nRF51 full flash (256 KB): `0x00000000..0x00040000`; app write window: `0x0001B000` len `0x00021000` (never touch `0x00000..0x1AFFF` or UICR).

</details>
