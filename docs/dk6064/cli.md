# DK6064 Host CLI & Vendor Protocol

`scripts/dk6064/dk6064_cli.py` talks to the custom firmware over the Vial Raw HID interface.

| Host | Backend | Setup |
| --- | --- | --- |
| macOS | `hidapi` | `pip3 install hidapi`; accept "Allow accessory to connect" once |
| Linux | `/dev/hidrawX` | udev rule (see [flashing.md](./flashing.md)); `hidapi` used as fallback |

## Commands

```bash
python3 scripts/dk6064/dk6064_cli.py info                 # VIA/Vial versions, UID, layers, Vial definition size
python3 scripts/dk6064/dk6064_cli.py telemetry            # power state, clocks, timers, counters
python3 scripts/dk6064/dk6064_cli.py set-power --light-ms 50 --deep-sec 300 --wake-ms 20 --led-flags 0x07
python3 scripts/dk6064/dk6064_cli.py lock                 # Soft-Lock
python3 scripts/dk6064/dk6064_cli.py unlock
python3 scripts/dk6064/dk6064_cli.py mode ble             # force wireless (auto | usb | ble)
python3 scripts/dk6064/dk6064_cli.py host via             # switch host protocol (vial | via), persisted in NV
python3 scripts/dk6064/dk6064_cli.py ble-cmd ch3          # unpair | ch1 | ch2 | ch3 | 24g
python3 scripts/dk6064/dk6064_cli.py test-key 0x04        # types "a" on the active transport
python3 scripts/dk6064/dk6064_cli.py bootloader           # jump to TinyUF2
python3 scripts/dk6064/dk6064_cli.py flash firmware/dk6064/build/dk6064.uf2
```

On macOS prefer `ESC` + plug in for flashing (see [flashing.md](./flashing.md)).

## Vendor HID commands (`0xFD`)

| Command | Payload | Reply / effect |
| --- | --- | --- |
| `0xFD 0x01` | — | Telemetry: state (`0` USB, `1` BLE, `2` light STOP, `3` deep sleep, `4` Soft-Lock), VBUS, transport, override, `WK_PIN`, SYSCLK, LED flags, timers, STOP counters, BLE TX/RX, NV slots, last wake source |
| `0xFD 0x02` | `mode` | Transport override: `0` auto, `1` USB, `2` BLE |
| `0xFD 0x03` | `light_ms:u16, deep_sec:u16, wake_ms:u16, led_flags:u8` | Save power settings |
| `0xFD 0x04` | `cmd` | Bluetooth action: `0x04` unpair, `0x07`–`0x09` channel 1–3, `0x0A` 2.4 GHz |
| `0xFD 0x05` | `mods, keycode` | Synthetic key press + release |
| `0xFD 0x06` | — | Last 16 UART bytes from the radio, spurious-wake count (`[24..27]`), Soft-Lock count (`[28..31]`) |
| `0xFD 0x07` | `0` / `1` | Unlock / lock |
| `0xFD 0x10` | — | Firmware version (`major, minor, patch, nv_ver, vial_proto, host_mode, git_hash BE, dirty, "cfw"`) |
| `0xFD 0x11` | `0` / `1` | Switch host mode (`0` Vial, `1` VIA), saves NV, blinks ESC LED (`1` or `2`) |
| `0xFD 0xB0`, VIA `0x0B` | — | Reboot into TinyUF2 |

VIA/vendor replies echo the command byte; Vial `0xFE` replies carry raw data. On macOS the first report after opening the device can be stale, so the CLI opens the device once, drains queued reports, and skips replies whose first byte does not match.

## UART frames to the nRF51822 (115200 8N1)

| Frame | Bytes |
| --- | --- |
| Keyboard (6KRO) | `FD 00 mods 00 k0 k1 k2 k3 k4 k5 FF` |
| Consumer | `FD 0B lo hi FF` |
| System | `FD 0C lo hi FF` |
| Action | `FD cmd 01 01 01 01 01 01 01 01 FF` (`cmd` as in `0xFD 0x04`) |

The radio also reacts to `0x69` (battery query) and `0x73` (re-pair) inside a keyboard report. The radio sends Caps Lock state back over UART.
