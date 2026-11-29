# Shared Platform — STM32F401RBT6 + nRF51822

## STM32F401RBT6 [VERIFIED part on both boards]
- Cortex-M4F, max 84 MHz, 128 KB Flash nominal (sectors 0–3 16 KB, 4 64 KB, 5 128 KB; MTKB60BLE bootloader exposes 256 KB), 64 KB RAM, LQFP-64, USB 2.0 FS OTG (4 bidirectional EPs incl. EP0).
- Datasheet-class currents: Run 84 MHz ~21–32 mA; 48 MHz HSE+PLL ~11–13 mA; 16 MHz HSI ~4–6 mA (VOS3); STOP (LP regulator + flash power-down) ~10–15 µA typ, up to ~42 µA; Standby ~2.4 µA (loses RAM, limited wake pins -> unsuitable for matrix wake).
- STOP wake via EXTI0–15 (one line per pin number, any port via SYSCFG) + RTC wakeup (EXTI22). Use LSI for RTC when an LSE pin is reused (both boards: `PC14`).
- `OTG_FS`: set `GCCFG.NOVBUSSENS=1` when `PA9` is not VBUS.
- RDP level 1 -> 0 regression mass-erases flash (bootloader included).

## nRF51822 [VERIFIED part]
- Cortex-M0, BLE + Gazell 2.4 GHz. Vendor radio firmware: **never erase / DFU** (no recovery without a dump).
- Controlled by STM32 over `USART1` `PA9`/`PA10` 115200 8N1 + wake pin `PA15` (HIGH awake, LOW sleep).
- Connected-idle current depends on (unknown) connection interval: est. 0.15–0.6 mA.

## UART frames (common to both boards)
| Direction | Frame | Bytes |
| --- | --- | --- |
| TX | Keyboard 6KRO | `FD 00 mods 00 k0..k5 FF` |
| TX | Consumer | `FD 0B lo hi FF` |
| TX | System | `FD 0C lo hi FF` |
| TX | Action | `FD cmd 01×8 FF`: `04` unpair, `07` ch1, `08` ch2, `09` ch3, `0A` 2.4G |

Board extensions (battery, RX frames, forbidden commands): see each board's files.

## Board differences
| Item | DK6064 | MTKB60BLE |
| --- | --- | --- |
| Radio | Raytac MDBT40 | "TNT-BT M V2" (`nRF51822-QFAA`) |
| Bootloader | TinyUF2 0.8.0, family `0x57755A57`, magic `0xF01669EF` @ `0x2000FFFC` | Plum UF2 0.0.1, family `0xABCDF401`, magic `0xC220B134` @ `0x2000FC00` |
| Stack ceiling | `0x2000FFF0` | `0x2000FBF0` |
| Rows r0..r4 | `PA1,PA2,PA3,PA5,PA4` | `PA1,PA2,PA3,PA4,PA5` (r3/r4 swapped) |
| VBUS | `PC14` (EXTI14) | `PC10` (EXTI10, shared with `PA10` RX) |
| LEDs | `PC3` ESC, `PB7` mode, `PB5` caps | `PC11` ESC, `PB8` caps |
| Battery | `0x69` radio query | no divider; VDDA low-battery levels, `FD 0D` |
| Vial protocol | 5 | 6 |
| NV magic | `"DK64"` v3 | `"MT60"` v1 |

## Shared code
- `firmware/third_party/` (CMSIS, TinyUSB). `scripts/bin2uf2.py` (`--family/--base/--max-size/--sp-max`; DK6064 defaults), `scripts/gen_vial_def.py <json> <out> --uid <hex>`.
- No `firmware/common/` yet: extract (`matrix`, `keymap`, `power_save`, `flash_store`, `vial_hid`, `usb_descriptors`) only after MTKB60BLE verification is complete.

## Shared low-power levers
STOP within ms of last key (row EXTI wake), HSI on battery with HSE/PLL/USB off, analog unused pins, radio sleep after idle, no backlight. Board quiescent (LDO/charger/divider) unmeasured on both boards.

## Host notes
- macOS: first connect needs "Allow accessory to connect" (device stays `!registered`, no HID). CLIs use `hidapi`; stale report right after open -> open once, drain, match echo byte.
- Linux: CLIs use hidraw; udev rule needed for non-root. BlueZ headless pairing: `agent off` -> `agent NoInputNoOutput` -> `default-agent`; `trust` only after `pair`; with existing bond use `mode ble` + `bluetoothctl --timeout 5 scan on` (do not resend channel command).
- SSH mount blocked by Polkit: `sudo mount -o uid=$(id -u),gid=$(id -g) /dev/disk/by-label/<LABEL> /mnt/uf2`.
