# MTKB60BLE Firmware Design

Source: [`firmware/mtkb60ble/`](../../firmware/mtkb60ble/) (file layout in its [README](../../firmware/mtkb60ble/README.md)). Bare-metal C + TinyUSB on the `STM32F401RBT6`, replacing the stock QMK/Vial image. The stock radio firmware is kept and driven over UART.

## Power states

| State | Behaviour |
| --- | --- |
| USB active | 48 MHz from the crystal; radio asleep unless Bluetooth mode is forced |
| Bluetooth active | 16 MHz internal oscillator; crystal, PLL and USB off |
| Light STOP (50 ms idle) | Radio awake; wake on key or UART data; USB detect polled every 2 s inside STOP |
| Deep sleep (300 s idle) | Radio asleep; wake on key or USB |
| Soft-Lock | Radio asleep; wake only for `Space + U` or USB |

## Design decisions

| Topic | Decision | Reason |
| --- | --- | --- |
| Shared EXTI10 line | Light STOP routes it to UART RX and polls USB detect; deep sleep and Soft-Lock route it to USB detect | `PA10` and `PC10` share one interrupt line |
| Battery | Low-battery levels from the MCU supply voltage (`VREFINT`) | `PB0` has no divider, so no real percentage is possible |
| Settings | Erase the stock settings sector only on the first save | A trial boot stays fully reversible |
| Vial | Protocol 6 with the stock custom-key order and a new UID | Stock keymaps keep their meaning; the UID tells custom firmware apart from stock |
| Radio update mode | Not bound, not sent, rejected by the CLI and firmware | It cannot be recovered from |
| Image size | At most 64 KB, CRC-stamped | Works around the bootloader's skip/erase behaviour |
| Robustness | Boot CRC check and fault guard | A bad build always ends up in the bootloader |

## Battery detection

When the LiPo drops below about 3.4 V the 3.3 V regulator can no longer hold its output and the supply starts to fall. The firmware maps it to three levels: `≥ 3250 mV` = 100 %, `< 3250 mV` = 15 %, `< 3100 mV` = 5 %. A drop needs 3 readings in a row; recovery needs 40 mV of margin. The thresholds still need a real discharge test.
