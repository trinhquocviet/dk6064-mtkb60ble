# MTKB60BLE Hardware Troubleshooting & Measurement Guide

Practical troubleshooting table for hardware-in-the-loop bring-up, plus safe procedures for measuring board voltage and battery current. Wiring and safety limits live in [hardware.md](./hardware.md) and [flashing.md](./flashing.md).

## Quick Triage

| Symptom | Likely Cause & Action |
| --- | --- |
| GDB returns `Cannot access memory at 0x4...` / `0xE004...` | Run `set mem inaccessible-by-default off` before `target extended-remote` (Black Magic Probe maps flash/RAM only) |
| Board HardFaults right after a macOS UF2 copy | macOS mass-storage copy can silently drop a block; re-flash (`cp -X` or `kbdctl.py flash`) and verify version/readback |
| `nRF51` SWD scan fails | Set OpenOCD `adapter speed 250` **after** `target/nrf51.cfg` (`>= 125 kHz` nRF51 DIF floor); ensure target is powered and wake line is not holding it in deep sleep |
| `nRF51` shows HardFault (`pc ~0x6B0`, zeroed stack) with probe attached on USB | Normal in Debug Interface Mode: `sd_power_system_off()` is emulated while RAM is cut. Detach probe and power-cycle USB + battery for 5 s |
| High idle battery drain (`~4–5 mA`) right after SWD | SWD debug latch keeps STOP clocks / emulated System OFF active. Detach probe and disconnect battery for 5 s |
| Auto-repeat burst while typing over BLE during nRF51 SWD probe | `SWDIO/nRESET` (pin 23) reset the nRF51 mid-keystroke. Do not type over BLE while probing the nRF51 header |
| Caps LED lights only briefly in BLE | Expected: MCU enters Light STOP after `50 ms` idle and turns LEDs off to save battery |
| Both SWD probes fail (`cannot read IDR` / `SWD scan failed`) | Target unpowered (neither probe supplies `3V3` while battery/USB disconnected). Plug in USB-C (with probe `3V3` removed) and retry |

## Measuring Voltage & Battery Current

> [!CAUTION]
> Never place a multimeter in current (`A`/`mA`/`µA`) mode across power rails (short circuit). Max `3.6 V` on any MCU pin.

### Voltage (DC V, black lead on GND)
GND references: 4-pin SWD square pad (`1`), battery JST round pin, or USB-C shield.

| Test Point | Expected | Notes |
| --- | --- | --- |
| Battery JST square pad (`B+`) | `3.0–4.2 V` | Li-Po cell voltage |
| Either 4-pin SWD pad `2` (`3V3`) | `~3.28–3.31 V` | Shared 3.3 V LDO rail for STM32 and nRF51 |
| Firmware view (USB) | `vdda_mv ~3300` | `python3 scripts/kbdctl.py battery --fresh` (`VREFINT`) |

### Series Battery Current
1. Unplug USB-C and detach all SWD probes completely (probes leak current and latch debug mode).
2. Wire the ammeter **in series** with the battery `B+` lead; bridge the meter with a temporary jumper during boot to avoid brownout, then remove the jumper.
3. Use the `mA` range while active/advertising; switch to `µA` only after entering Deep Sleep (a `µA` shunt drops enough voltage on BLE TX peaks to brown out the board).
4. To enter Deep Sleep faster during testing, temporarily lower `deep_sleep_sec` over USB (`kbdctl.py set-power ... --deep-sleep-sec 30`), then restore `300` afterwards.
5. Handheld multimeters cannot accurately average millisecond BLE current spikes; use a Nordic PPK2, Joulescope, or µCurrent + oscilloscope for average-current budgeting (`<= 240 µA`).

---

<details>
<summary>LLM Reference — Verified Hardware Failure Modes & Root Causes</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### SWD & Bootloader Issues
- **GDB peripheral reads (`[VERIFIED]`)**: BMP requires `set mem inaccessible-by-default off` to read `0xE0042000` (`DBGMCU`), `0x1FFF7A22` (flash size), `0x40023C14` (`FLASH_OPTCR`).
- **Bootloader jump over SWD (`[VERIFIED]`)**: writing `0xC220B134` to `0x2000FC00` + `AIRCR` (`0xE000ED0C = 0x05FA0004`) or NRST pulse enters PlumBootloader (`STM32F4Plum` mounts only when USB-C is connected to host; drive holds `CURRENT.UF2`, `INDEX.HTM`, `PLUM_UF2.TXT`).
- **macOS UF2 silent block drop (`[VERIFIED]`)**: mass-storage `cp` can return success with a missing 256 B block (observed block 1 erased -> `UNDEFINSTR` in `SystemInit`). Always verify running image after UF2 flash.
- **Large SWD `load` over wireless probes (`[VERIFIED]`)**: 192 KB single-command loads can drop mid-transfer; write and verify one sector at a time. Never touch Sectors 0–2 (`0x08000000..0x0800BFFF`).
- **nRF51 SWD DIF clock floor (`[VERIFIED]`)**: Nordic nRF51 Debug Interface wakeup requires `>= 125 kHz` (nRF51 RM §23.1). In OpenOCD `0.12`, place `-c "adapter speed 250"` **after** `-f target/nrf51.cfg` (which otherwise overrides to `1000 kHz`). Once attached, `DPIDR = 0x0BB11477` (`Cortex-M0 r0p0`), `RBPCONF = 0xFFFFFFFF`, `CONFIGID = 0xFFFF00D1`.
- **nRF51 emulated System OFF in Debug Mode (`[VERIFIED]`)**: when `WK_PIN` is LOW (e.g. USB mode) with an SWD probe attached, `sd_power_system_off()` emulates sleep by cutting RAM while the CPU runs -> reads as HardFault (`pc ~0x6B0..0x6B4`, IPSR `3`, zeroed stack). In 2.4 GHz mode this loops resets and burns NV counter records (~54/min). Clear by detaching probe + full USB/battery power cycle.
- **nRF51 `SWDIO/nRESET` contention (`Inference`)**: probing nRF51 pin 23 while typing over BLE can pin-reset the radio mid-report, leaving the last key held on the host until supervision timeout.

### Firmware & Radio Root Causes Fixed (`[VERIFIED]`)
- **Caps LED stuck on in BLE**: stock/custom nRF51 sends `FD 01 01 FF` = on, `FD 01 02 FF` = off (fixed `ble_bridge.c` to check `val == 1`).
- **S130 RAM base**: `S130 v2.0.1` requires `APP_RAM_BASE_ADDR = 0x20002080` matching linker `ORIGIN(RAM)` (checked by `make ram-base-check`).
- **Space matrix coordinate**: physical Space is `(4,3)` / `(4,7)` / `(4,8)`; `(4,6)` is unwired.
- **2.4 GHz AES & lockout bugs**:
  1. Compiler elided copies into `NRF_ECB` buffer -> fixed with compiler memory barriers + NIST FIPS-197 AES self-test at 2.4G init.
  2. Retrying a dropped encrypted frame with a new AES counter caused Unifying receiver `24.11` to ignore subsequent encrypted frames (while unencrypted `0xC3` media keys still worked) -> fixed by caching and resending the byte-identical frame with the same counter on retries.
- **Python `hid` package API**: both `hid.device()` (`cython-hidapi`) and `hid.Device` are supported in `scripts/kbd/transport.py`.

</details>
