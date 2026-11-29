# MTKB60BLE Battery Life

> **Estimates only.** No current has been measured yet.

Assumptions: 1800 mAh LiPo (about 1620 mAh usable), custom firmware, Bluetooth connected while typing, deep sleep after 5 minutes idle.

| Use | Estimated drain | Runtime |
| --- | --- | --- |
| 4 h typing per day | ~4.4 mAh/day | ~1 year in theory; LiPo self-discharge limits it to ~6–9 months |
| 8 h typing per day | ~7.5 mAh/day | ~7 months in theory, ~5–7 months in practice |
| 10 h heavy typing per day | ~11.4 mAh/day | ~4–5 months |

Largest unknowns: radio current while connected, and the board's own idle current. It is verified that the radio sleeps in deep sleep on battery.

## How to measure

- Best: a multimeter (mA / µA range) or power analyser in series with the battery; record advertising, connected idle, typing, deep sleep and Soft-Lock.
- Voltage method: rest the cell for 1–2 hours after charging, then compare over 24–72 hours. Shorter tests cannot separate consumption from voltage relaxation.
- Worst case: `mtkb60ble_cli.py set-power --light-ms 50 --deep-sec 0 --wake-ms 20 --led-flags 7` with the host's Bluetooth off keeps the radio advertising. Restore `--deep-sec 300` afterwards.
