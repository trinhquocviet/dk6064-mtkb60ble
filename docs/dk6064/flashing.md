# DK6064 Build, Flash & Recovery

## Build and test

Requirements: `arm-none-eabi-gcc`, `python3`, a host C compiler (`cc`).

```bash
make -C firmware/dk6064 clean all test
```

- Output: `firmware/dk6064/build/dk6064.uf2` (0.4.0_cfw: 24 192 B, 95 UF2 blocks at `0x08010000`).
- `make test` runs the host unit tests (`tests/test_firmware.c`, 6 suites) and `tests/test_vial_json.py`.
- `scripts/bin2uf2.py` refuses images that touch `0x08000000–0x0800FFFF`, exceed 64 KB, or overlap the bootloader magic word.
- The Vial definition is generated from `firmware/dk6064/vial/dk6064.vial.json` by `scripts/gen_vial_def.py` (Make does this automatically).

## Enter the bootloader

| Method | Works from |
| --- | --- |
| `Fn + Enter` | Any firmware |
| Hold `ESC` (or `9`) while plugging in USB | Any firmware; most reliable on macOS |
| `python3 scripts/dk6064/dk6064_cli.py bootloader` | Custom firmware (USB HID command) |

The bootloader shows up as a USB drive named **`BLADEFLY`**.

## Flash on macOS

```bash
# hold ESC while plugging in USB -> /Volumes/BLADEFLY appears
cp firmware/dk6064/build/dk6064.uf2 /Volumes/BLADEFLY/
```

- `cp` usually ends with `Input/output error` or `Device not configured`: the bootloader reboots as soon as it receives the last block. This is normal.
- After a remote `bootloader` command the Mac attached the mass-storage driver but never mounted `BLADEFLY` (tested once). Use `ESC` + plug in on macOS.
- On first boot on a new Mac, accept **"Allow accessory to connect?"** ([host notes](../platform.md#host-notes)).

## Flash on Linux

```bash
python3 scripts/dk6064/dk6064_cli.py flash firmware/dk6064/build/dk6064.uf2
```

The CLI jumps to the bootloader, waits for `BLADEFLY`, and copies the file. Over SSH, where `udisksctl` is blocked by Polkit:

```bash
python3 dk6064_cli.py bootloader && sleep 3
sudo mkdir -p /mnt/uf2
sudo mount -o uid=$(id -u),gid=$(id -g) /dev/disk/by-label/BLADEFLY /mnt/uf2
cp dk6064.uf2 /mnt/uf2/ && sync
```

Linux needs a udev rule for non-root HID access:

```text
# /etc/udev/rules.d/99-dk6064.rules
SUBSYSTEM=="hidraw", ATTRS{idVendor}=="45d4", ATTRS{idProduct}=="0111", MODE="0666"
```

## Upgrading settings

Settings and keymap survive firmware updates. When 0.3.0 or newer boots on a board that ran 0.2.1 or older, it converts the old F14–F24 command keys to the new named keys and fixes the ISO key codes; everything else (power settings, your own keys) is kept.

## Recovery

1. Enter the bootloader (`ESC` + plug in).
2. Copy a known-good image to `BLADEFLY` (keep your own copies, for example in the git-ignored `temp/backup/`; TinyUF2 cannot read the installed firmware back):
   - previous custom firmware: the `.uf2` you saved before flashing
   - stock vendor firmware: `cbh401_6064_6064.uf2`

The bootloader itself is never modified, so the board can always be recovered over USB.
