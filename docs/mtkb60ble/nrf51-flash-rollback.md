# nRF51822 SWD Flash & Rollback Runbook

Safe SWD procedure for the one-time installation of the custom nRF51822 radio image (`nrf51_full.hex`: 4 KB loader + app + image record) and rollback to a local stock backup. Once installed, subsequent radio updates run over USB via `kbdctl.py radio-flash` ([flashing.md](./flashing.md)).

> [!CAUTION]
> **Hard Safety Rules**
> - **Scope**: write only `0x0001B000..0x0003BFFF` (`132 KB`). Never erase or write MBR (`0x00000..0x00FFF`), SoftDevice `S130 v2.0.1` (`0x01000..0x1AFFF`), or UICR (`0x10001000..`).
> - **Never run `nrf51 mass_erase` or `ERASEALL`**.
> - **Never connect probe `3V3`** while battery or USB-C is attached; max `3.6 V`; disconnect any separate `NRST` wire (nRF51 pin 23 is shared `SWDIO/nRESET`).
> - **Back up first**: keep a verified 256 KB local dump (`nrf51_flash_256k.bin`, `nrf51_uicr.bin`, `nrf51_ficr.bin`) offline before writing.

## Prerequisites

- Local backup directory `<BACKUP_DIR>` (git-ignored) containing a verified `262,144 B` stock dump `nrf51_flash_256k.bin`.
- Built image `firmware/mtkb60ble/nrf51/build/nrf51_full.hex` (pass `ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1` to include 2.4 GHz).
- Any **3.3 V GPIO / SWD reader/programmer** + OpenOCD `0.12`, connected to nRF51 SWD pads (`GND`, `SWDIO`, `SWCLK`). You do **not** need Farpatch or a specific probe — any 3.3 V SWD adapter works (ST-Link V2, DAPLink / CMSIS-DAP, J-Link, Raspberry Pi / SBC GPIO via `linuxgpiod`/`sysfsgpio`, FT232H, RP2040 `debugprobe`, etc.; swap `-f interface/cmsis-dap.cfg` below for your adapter).
- Battery-only power (`>= 3.40 V`, USB-C unplugged, probe `3V3` disconnected); BLE/2.4 GHz link idle, do not type or disconnect power during writes.

## 1. Read-Only Pre-Flight Check

Verify `UICR.RBPCONF` is unlocked (`0xFFFFFFFF`) and dump flash for a read-only MBR + SoftDevice check:

```sh
openocd -f interface/cmsis-dap.cfg -c "transport select swd" -f target/nrf51.cfg -c "adapter speed 250" \
  -c "init" -c "halt" \
  -c "mdw 0x10001004 1" \
  -c "dump_image <BACKUP_DIR>/session1_256k.bin 0x00000000 0x00040000" \
  -c "reset run" -c "shutdown"
```

Abort if `RBPCONF != 0xFFFFFFFF` or if MBR + SoftDevice (`0x00000..0x1AFFF`, `110,592 B`) in `session1_256k.bin` differs from `nrf51_flash_256k.bin`.

## 2. Flash & Verify (`nrf51_full.hex`)

Run in a single halted session that captures `pre_write_256k.bin` immediately before erase, so the radio app cannot modify NV (`0x3C000..0x3FFFF`) between the pre-erase dump and `post_nv.bin` (if retrying after a failed write, use a new dump filename so `pre_write_256k.bin` is never overwritten):

```sh
openocd -f interface/cmsis-dap.cfg -c "transport select swd" -f target/nrf51.cfg -c "adapter speed 250" \
  -c "init" -c "halt" \
  -c "dump_image <BACKUP_DIR>/pre_write_256k.bin 0x00000000 0x00040000" \
  -c "flash erase_address 0x0001B000 0x00021000" \
  -c "flash write_image firmware/mtkb60ble/nrf51/build/nrf51_full.hex" \
  -c "verify_image firmware/mtkb60ble/nrf51/build/nrf51_full.hex" \
  -c "dump_image <BACKUP_DIR>/post_mbr_sd.bin 0x00000000 0x0001B000" \
  -c "dump_image <BACKUP_DIR>/post_nv.bin 0x0003C000 0x00004000" \
  -c "reset run" -c "shutdown"
```

Verify locally that `post_mbr_sd.bin` matches bytes `0..110591` and `post_nv.bin` matches bytes `245760..262143` of `pre_write_256k.bin` (captured in the same halted session). On any mismatch, run the rollback below immediately.

## 3. Post-Flash Power Cycle & Check

1. Detach the SWD probe.
2. Disconnect both USB-C and battery for `>= 5 s` to clear Debug Interface Mode (otherwise System OFF is emulated and flash write protection is bypassed).
3. Reconnect power, verify `python3 scripts/kbdctl.py radio-info`, and test BLE / 2.4 GHz typing.

## 4. Rollback to Stock

Slice `0x1B000..0x3FFFF` (`151,552 B`) from `pre_write_256k.bin` and restore in one halted session:

```sh
dd if=<BACKUP_DIR>/pre_write_256k.bin of=<BACKUP_DIR>/nrf51_restore.bin bs=4096 skip=27 count=37

openocd -f interface/cmsis-dap.cfg -c "transport select swd" -f target/nrf51.cfg -c "adapter speed 250" \
  -c "init" -c "halt" \
  -c "flash erase_address 0x0001B000 0x00025000" \
  -c "flash write_image <BACKUP_DIR>/nrf51_restore.bin 0x0001B000 bin" \
  -c "verify_image <BACKUP_DIR>/nrf51_restore.bin 0x0001B000 bin" \
  -c "dump_image <BACKUP_DIR>/rollback_mbr_sd.bin 0x00000000 0x0001B000" \
  -c "reset run" -c "shutdown"
```

Confirm `rollback_mbr_sd.bin` matches bytes `0..110591` of `nrf51_flash_256k.bin`, then detach the probe and power-cycle.

---

<details>
<summary>LLM Reference — nRF51 SWD Memory Slices, BSD cmp & Abort Invariants</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### Flash Regions (`nRF51822-QFAA`, 256 KB = `0x40000`)
| Region | Address | Byte Offset | Length | Flash Action |
| --- | --- | --- | --- | --- |
| MBR + `S130 v2.0.1` | `0x00000000..0x0001AFFF` | `0` | `0x1B000` (`110,592 B`) | **Read-only; never erase/write** |
| Loader + App + Record | `0x0001B000..0x0003BFFF` | `110,592` | `0x21000` (`135,168 B`) | Erased & written by `nrf51_full.hex` |
| NV Bond / RF24 / Reserved | `0x0003C000..0x0003FFFF` | `245,760` | `0x04000` (`16,384 B`) | Untouched on flash; restored on rollback (`0x25000` = `151,552 B` total) |
| UICR | `0x10001000..` | — | — | **Never write** (`RBPCONF` @ `0x10001004` must read `0xFFFFFFFF`) |

### OpenOCD & Host Compare Invariants (`[VERIFIED]`)
- **Command order**: `-f interface/cmsis-dap.cfg -c "transport select swd" -f target/nrf51.cfg -c "adapter speed 250"` (`adapter speed` must follow `target/nrf51.cfg`; `< 125 kHz` fails nRF51 DIF wakeup).
- **Cross-platform slice compare**: macOS BSD `cmp -n N` fails with `EOF` when comparing files of different sizes even if the first `N` bytes match. Use:
  ```sh
  region_cmp() { cmp <(tail -c +$(($2 + 1)) "$1" | head -c "$5") <(tail -c +$(($4 + 1)) "$3" | head -c "$5"); }
  ```
  - Gate MBR+S130: `region_cmp <post_mbr_sd> 0 <pre_write_256k> 0 110592`
  - Gate NV: `region_cmp <post_nv> 0 <pre_write_256k> 245760 16384`
- **STM32/nRF51 UART wake upgrade order**: when upgrading from older builds with `20 ms` STM32 wake threshold / `50`-tick nRF51 UART idle tail, flash **STM32 first** (`10 ms` wake), then **nRF51** (`22`-tick `~21.5 ms` tail). Rollback in reverse order (nRF51 first, then STM32).

### Abort Criteria
- Any OpenOCD I/O error or timeout.
- `RBPCONF != 0xFFFFFFFF`.
- Any byte difference in `0x00000..0x1AFFF` or `verify_image` failure.
- Battery `< 3.40 V` during write.
- Probe disconnect mid-write: do **not** power-cycle until re-attaching, reading `DPIDR`, and running rollback if erase started.
- Note: NV differences in `0x3C000..0x3FFFF` between an older baseline backup and a fresh pre-write dump are expected (normal bond writes) and are **not** an abort.

</details>
