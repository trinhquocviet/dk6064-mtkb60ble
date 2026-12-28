# MTKB60BLE: Build, Flash & Rollback

> [!WARNING]
> Back up stock firmware first ([legacy/mtkb60ble](../../legacy/mtkb60ble/README.md)). Never send UART DFU (`0x0E`) to the radio module. Max `3.6 V` on any pin; never connect a probe `3V3` while battery or USB-C is attached.

## Build

Requirements: `arm-none-eabi-gcc`, `python3` (`pytest`, `ruff`, `hidapi`), host `cc` with AddressSanitizer.

```bash
make -C firmware/mtkb60ble/stm32 clean all test
make -C firmware/mtkb60ble/nrf51 clean all test ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1
make -C firmware/common/rf24 clean all test
```

Override STM32 version (each field `0..15`): `make -C firmware/mtkb60ble/stm32 FW_VERSION=2.2.1`.

Select configurator (mutually exclusive, configured in `firmware/common/stm32/config.mk`, default Vial; both outputs coexist without `clean`):
- Vial (default): `make -C firmware/mtkb60ble/stm32 all test` (`ENABLE_VIAL=1 ENABLE_VIA=0` -> `build/mtkb60ble.uf2`)
- VIA 13 only: `make -C firmware/mtkb60ble/stm32 all test ENABLE_VIAL=0 ENABLE_VIA=1` (-> `build/mtkb60ble-via.uf2`; sideload `via/mtkb60ble.via-v3.json` in `usevia.app`, hold `ESC + Enter` for 2 s on USB to unlock macros / matrix tester)

| Unit | Output | Notes |
| --- | --- | --- |
| STM32 (Vial / VIA) | `stm32/build/mtkb60ble.uf2` / `mtkb60ble-via.uf2` | Family `0xABCDF401`, base `0x08010000`, CRC-stamped, `<= 64 KB` |
| nRF51 (BLE only) | `nrf51/build/nrf51_full.hex`, `nrf51/build/nrf51_radio.upd` | Default `ENABLE_RF24=0` (~11 KB app). `.hex` = first SWD install, `.upd` = USB update |
| nRF51 (BLE + 2.4 GHz) | Same | Pass `ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1` (`RECEIVER=logitech` default, or `old`) |

## Flash STM32 (UF2)

One-command flash (jumps to bootloader, backs up drive files locally, writes UF2):

```bash
python3 scripts/kbdctl.py flash firmware/mtkb60ble/stm32/build/mtkb60ble.uf2 --unlock
```

Manual bootloader entry (`STM32F4Plum` drive mounts for ~60 s):
- Hold `ESC` (or `9`) while plugging in USB, **or**
- Double-tap the reset pad, **or**
- Run `python3 scripts/kbdctl.py boot --unlock`, **or**
- Press a mapped `QK_BOOT` key (held 3 s while unlocked).

Then copy `mtkb60ble.uf2` to `STM32F4Plum`. Reboot without bootloader (`2.1.0+`): `python3 scripts/kbdctl.py reboot --unlock`. Full CLI reference: [kbdctl.md](../codebase/kbdctl.md).

Built-in safety guards: boot CRC-32 check, 3-fault guard (returns to UF2 if 3 faults occur before 10 s uptime), and strict 64 KB Sector 4 size cap.

## Update nRF51 over USB (`2.2.0+`)

Requires one-time SWD install of `nrf51_full.hex` and STM32 `2.2.0+`. Keep USB-C plugged in:

```bash
python3 scripts/kbdctl.py radio-info
python3 scripts/kbdctl.py radio-flash firmware/mtkb60ble/nrf51/build/nrf51_radio.upd --unlock
```

- Build with `ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1` or the update will omit 2.4 GHz.
- Pairings, custom BLE name, and 2.4 GHz bond are preserved; wrong-board images are rejected.
- If interrupted, USB typing keeps working — re-run `radio-flash` (power-cycle USB + battery for 5 s if the loader does not respond). Details: [loader.md](../common/codebase/nrf51/loader.md).

## First-Time nRF51 Install (SWD)

> [!NOTE]
> First-time nRF51 installation, full backups, and SWD recovery require a **3.3 V GPIO / SWD reader/programmer** (`SWDIO`, `SWCLK`, `GND`). Any 3.3 V SWD-capable adapter works — you do **not** need Farpatch or a specific probe (e.g., ST-Link V2, DAPLink / CMSIS-DAP, J-Link, Raspberry Pi / SBC GPIO with OpenOCD, FT232H, RP2040, or Black Magic Probe); just adjust the OpenOCD `-f interface/...` config to match your adapter.

Connect a 3.3 V SWD / GPIO reader (`SWDIO` / `SWCLK` / `GND`, no probe `3V3`, USB-C powered; wiring in [hardware.md](./hardware.md)). Writes `0x1B000..0x3BFFF` only — MBR, `S130 v2.0.1` (`0x00000..0x1AFFF`), UICR, and bond pages stay untouched:

```bash
openocd -f interface/cmsis-dap.cfg -c "transport select swd" -f target/nrf51.cfg -c "adapter speed 250" \
  -c init -c "reset halt" \
  -c "flash erase_address 0x0001B000 0x00021000" \
  -c "flash write_image firmware/mtkb60ble/nrf51/build/nrf51_full.hex" \
  -c "verify_image firmware/mtkb60ble/nrf51/build/nrf51_full.hex" \
  -c "reset run" -c shutdown
```

After SWD, detach the probe and unplug the battery for 5 s to clear debug mode before sleep or power tests. Full verification and rollback steps: [nrf51-flash-rollback.md](./nrf51-flash-rollback.md).

## Roll Back to Stock

| Chip | Image | Method |
| --- | --- | --- |
| STM32 | `legacy/mtkb60ble/stm32/stock_app_restore.uf2` | Copy to `STM32F4Plum` (never copy raw `CURRENT.UF2` back) |
| nRF51 | Local 256 KB stock dump (app slice from `0x1B000`) | SWD per [nrf51-flash-rollback.md](./nrf51-flash-rollback.md) |

After restoring stock STM32 firmware, re-import the stock keymap from `legacy/mtkb60ble/stock-config/`.

---

<details>
<summary>LLM Reference — MTKB60BLE Build & Flash Contracts</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### STM32 Flash & UF2 Contract (`[VERIFIED]`)
- **Tooling**: `scripts/stamp_image.py` (CRC-32/MPEG-2 @ `0x1C`, len @ `0x20`) -> `scripts/bin2uf2.py --board mtkb60ble --sp-last` (family `0xABCDF401`, base `0x08010000`, max `0x10000`, `SP <= 0x2000FBF0`, block 0 emitted last).
- **Bootloader protection**: `0x08000000..0x0800BFFF` (Sectors 0–2) never erased or written. Plum UF2 ignores addresses `<= 0x0800FFFF`.
- **macOS quirk**: mass-storage copy can silently drop a block -> verify running version/CRC after UF2 flash (`kbdctl.py info` / `version`).
- **Stock rollback**: `stock_app_restore.uf2` (`71,168 B` repacked at `0x08010000`); raw `CURRENT.UF2` uses relative addresses `0x0..0x3FF00` and is ignored by Plum UF2. Custom -> stock -> custom round trip `[VERIFIED]`.

### nRF51 Flash & Update Contract (`[VERIFIED]`)
- **SWD first install**: `nrf51_full.hex` packs loader (`0x1B000..0x1BFFF`) + app (`0x1C000..0x3BBFF`) + confirmed record (`0x3BC00..0x3BFFF`). Erase range `0x0001B000` len `0x00021000` (`132 KB`).
- **OpenOCD invariant**: `adapter speed 250` must appear **after** `target/nrf51.cfg` (`>= 125 kHz` nRF51 DIF floor).
- **USB update**: `nrf51_radio.upd` (20-byte header + app) via `kbdctl.py radio-flash <file> --unlock` (`0xFD 0x13` -> UART `FD 14 01 A4 FF` -> loader `0xFB` protocol). `BOARD_ID = 1` checked by CLI and loader.
- **Post-SWD POR**: SWD latches Debug Interface Mode (emulated System OFF, `PROTENSET` bypassed) until full battery + USB power cycle (`>= 5 s`).

</details>
