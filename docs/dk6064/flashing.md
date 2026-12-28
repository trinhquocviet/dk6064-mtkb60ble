# DK6064: Build, Flash & Recovery

## Build

```bash
make -C firmware/dk6064/stm32 clean all test
make -C firmware/dk6064/nrf51 clean all test
```

Select STM32 configurator (mutually exclusive in `firmware/common/stm32/config.mk`, default Vial; both outputs coexist without `clean`): pass `ENABLE_VIAL=0 ENABLE_VIA=1` to build `dk6064-via.uf2` for VIA 13 instead of Vial (sideload `via/dk6064.via-v3.json` in `usevia.app`, hold `ESC + Enter` for 2 s on USB to unlock macros / matrix tester).

| Chip | Output | Use |
| --- | --- | --- |
| STM32 (Vial / VIA) | `firmware/dk6064/stm32/build/dk6064.uf2` / `dk6064-via.uf2` | `kbdctl.py flash <file> --unlock` (TinyUF2 family `0x57755A57`) |
| Radio (USB update) | `firmware/dk6064/nrf51/build/nrf51_radio.upd` | `kbdctl.py --board dk6064 radio-flash <file> --unlock` |
| Radio (first SWD install) | `firmware/dk6064/nrf51/build/nrf51_full.hex` | One-time SWD flash (`0x1B000..0x3BFFF`) |

## Host CLI (`kbdctl.py`)

Requires `pip install hidapi`. Pass `--board dk6064` when multiple boards are connected ([kbdctl.md](../codebase/kbdctl.md)):

```bash
python3 scripts/kbdctl.py --board dk6064 info
python3 scripts/kbdctl.py --board dk6064 status
python3 scripts/kbdctl.py --board dk6064 flash firmware/dk6064/stm32/build/dk6064.uf2 --unlock
```

## Update Radio over USB (`2.1.0+`)

Requires one-time SWD installation of `nrf51_full.hex` ([swd-bringup.md](./swd-bringup.md); erase `0x1B000` len `0x21000`, never full-chip erase).

> [!NOTE]
> First-time nRF51 installation and SWD backups require a **3.3 V GPIO / SWD reader/programmer** (`SWDIO`, `SWCLK`, `GND`). Any 3.3 V SWD-capable adapter works — you do **not** need Farpatch or a specific probe (e.g., ST-Link V2, DAPLink / CMSIS-DAP, J-Link, Raspberry Pi / SBC GPIO with OpenOCD, FT232H, RP2040, or Black Magic Probe).

Keep USB-C plugged in:

```bash
python3 scripts/kbdctl.py --board dk6064 radio-info
python3 scripts/kbdctl.py --board dk6064 radio-flash firmware/dk6064/nrf51/build/nrf51_radio.upd --unlock
```

If interrupted, USB typing keeps working — re-run `radio-flash`. Images built for MTKB60BLE are rejected automatically.

## Enter TinyUF2 Bootloader (`BLADEFLY`)

| Method | Works From |
| --- | --- |
| Hold `ESC` (or `9`) while plugging in USB | Any firmware (most reliable on macOS) |
| `Fn + Enter` | Stock / compatible keymap |
| `python3 scripts/kbdctl.py --board dk6064 boot --unlock` | Custom firmware (`0xFD 0xB0`) |

The bootloader mounts as a USB mass-storage drive named **`BLADEFLY`** (`INFO_UF2.TXT`).

## Flash on macOS

```bash
cp firmware/dk6064/stm32/build/dk6064.uf2 /Volumes/BLADEFLY/
```

- `cp` normally exits with `Input/output error` or `Device not configured` because TinyUF2 reboots immediately after the last block (`"copy_clean": false` in `kbdctl.py`).
- If `BLADEFLY` stays mounted after flashing, release all keys (`ESC` held from Vial unlock can re-enter TinyUF2) and copy once more.
- If a remote `boot` command does not mount `BLADEFLY`, replug while holding `ESC`.
- On first connect on macOS, accept **"Allow accessory to connect?"**.

## Flash on Linux

```bash
python3 scripts/kbdctl.py --board dk6064 flash firmware/dk6064/stm32/build/dk6064.uf2 --unlock
```

Over headless SSH (where Polkit blocks automount):

```bash
python3 scripts/kbdctl.py --board dk6064 boot --unlock && sleep 3
sudo mkdir -p /mnt/uf2
sudo mount -o uid=$(id -u),gid=$(id -g) /dev/disk/by-label/BLADEFLY /mnt/uf2
cp firmware/dk6064/stm32/build/dk6064.uf2 /mnt/uf2/ && sync
```

Udev rule for non-root HID access (`/etc/udev/rules.d/99-keyboards.rules`):

```text
SUBSYSTEM=="hidraw", ATTRS{idVendor}=="45d4", ATTRS{idProduct}=="0111", MODE="0666"
SUBSYSTEM=="hidraw", ATTRS{idVendor}=="1915", ATTRS{idProduct}=="520b", MODE="0666"
```

## Recovery

TinyUF2 (`0x08000000..0x0800BFFF`) is never modified and cannot read back installed flash (`CURRENT.UF2` reads zeros). Keep local copies of known-good `.uf2` images. To recover, hold `ESC` while plugging in USB and copy either a previous custom `.uf2` or the stock image `legacy/dk6064/stm32/cbh401_6064_6064.uf2` ([legacy/dk6064/README.md](../../legacy/dk6064/README.md)).

---

<details>
<summary>LLM Reference — DK6064 Build, TinyUF2 & Radio Update Contracts</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### STM32 TinyUF2 Contract (`[VERIFIED]`)
- **Packing**: `scripts/stamp_image.py` -> `scripts/bin2uf2.py --board dk6064 --sp-last` (family `0x57755A57`, base `0x08010000`, max `0x10000`, `SP <= 0x2000FFF0`, block 0 last).
- **Bootloader**: TinyUF2 `0.8.0` (`239A:005D`), volume `BLADEFLY` (`INFO_UF2.TXT`), `0x08000000..0x0800BFFF` protected. `CURRENT.UF2` reads zeros (no auto-backup by `kbdctl.py`).
- **Stock note**: stock vendor UF2 ignores VIA `0x0B` bootloader jump -> first flash requires `ESC` + plug or `Fn + Enter`.
- **macOS quirk**: `cp` ending in `EIO`/`ENXIO` is normal TinyUF2 reset; holding `ESC` through reboot re-enters TinyUF2 (`Inference`).

### nRF51 Radio Install & USB Update (`[VERIFIED]`)
- **SWD first install**: erase `0x0001B000` len `0x00021000`, write & verify `firmware/dk6064/nrf51/build/nrf51_full.hex` (`BOARD_ID = 2`), detach probe, power-cycle battery `>= 5 s`.
- **USB update**: `kbdctl.py --board dk6064 radio-flash <file>.upd --unlock` (verified 10/10 updates outside debug mode, 10–14 s each, `PROTENSET0 = 0x0FFFFFFF`).
- **Cross-flash guard**: loader and `kbdctl.py` reject mismatched `BOARD_ID` (`1` MTKB60BLE vs `2` DK6064).

</details>
