# MTKB60BLE scripts

| Script | Purpose |
| --- | --- |
| [`mtkb60ble_backup.py`](./mtkb60ble_backup.py) | Read-only USB VIA/Vial/EEPROM backup tool (`0x1915:0x520B`) for the **stock** firmware. Supports `--probe-bootloader` and `--grab-uf2 --timeout 60` (`PLUM_UF2.TXT` / `INFO_UF2.TXT` fast capture before PlumBootloader's ~60 s timeout). |
| [`mtkb60ble_cli.py`](./mtkb60ble_cli.py) | Host CLI for the **custom** firmware (Linux hidraw / macOS `hidapi`). |

## `mtkb60ble_cli.py`

| Command | Action |
| --- | --- |
| `info` | Firmware version (`0xFD 0x10`), VIA/Vial protocol, host mode, UID, layer count, Vial definition size |
| `status` (`telemetry`) | `0xFD 0x01` power telemetry + uptime + battery + UART diagnostics |
| `battery [--cached] [--probe pu\|pd]` | `0xFD 0x08`: coarse level `OK`/`LOW`/`CRITICAL` (BLE `100/15/5`) from VDDA (PB0 has no divider), `vdda_mv`, `VREFINT` raw, sample count, last BLE `FD 0D` |
| `fault` | `0xFD 0x09`: fault-guard record (consecutive count, last IPSR/PC, total) from RTC `BKP1R..4R` |
| `led-test {off,pc11,pa8,pb8,all} [--seconds N]` | `0xFD 0x0A`: force LEDs (ESC=`pc11`, Caps=`pb8`, `pa8` = no visible LED) |
| `adc-probe` | `0xFD 0x0C`: PB0-only ADC diagnostic (analog / pull-up / pull-down, 3 sample times) |
| `mode auto\|usb\|ble` | Transport override |
| `host vial\|via` | `0xFD 0x11`: switch and persist host mode (`vial` = proto 9, `via` = proto 13) |
| `power` (`set-power`) | Save light-STOP / deep-sleep / wake delay / LED flags (timeout `2.0 s`: Sector 3 erase can stall ~0.8 s) |
| `ble unpair\|ch1\|ch2\|ch3\|24g` (`ble-cmd`) | nRF action; `0x0E` (`RADIO_DFU`) is never sent and is rejected by the firmware |
| `key`, `lock`, `unlock`, `diag` | Synthetic keypress, Soft-Lock control, live matrix + UART RX diagnostics |
| `boot [--vendor]` (`bootloader`) | Jump to PlumBootloader (`VIA 0x0B` or `0xFD 0xB0`) |
| `flash <file.uf2>` | Validates the UF2 (magic, family `0xABCDF401`, every block in `0x08010000..0x0803FFFF`, sequence), enters/finds `PLUM_UF2.TXT` volume, copies, waits for reboot |

`flash` rejects the raw `CURRENT.UF2` dump (relative addresses `0x00000000..`) and accepts a repacked stock restore image ([how to make one](../../docs/mtkb60ble/flashing.md#back-up-the-stock-firmware-first)).

Shared tools: [`../bin2uf2.py`](../bin2uf2.py) (`--family`, `--base`, `--max-size`, `--sp-max`) and [`../gen_vial_def.py`](../gen_vial_def.py).
