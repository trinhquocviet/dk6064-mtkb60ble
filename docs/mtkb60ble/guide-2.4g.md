# 2.4 GHz Guide (Logitech Unifying Receiver)

Pair and use MTKB60BLE in 2.4 GHz mode with a Logitech Unifying receiver via [Logi Web Connect](https://logiwebconnect.com/) (no software install needed).

> [!NOTE]
> This is unofficial, Unifying-compatible device support and is not made or endorsed by Logitech.

## Requirements

| Item | Detail |
| --- | --- |
| Receiver | Logitech **Unifying** receiver (tested with USB `046d:c52b`, firmware `24.11`; up to 6 slots). Bolt receivers are unsupported. |
| Firmware | nRF51 image built with 2.4 GHz enabled (`ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1`). |
| Browser | Chrome or Edge (macOS); Chrome, Edge, or Opera (Windows). Safari and Firefox lack WebHID. |

Skip receiver firmware updates offered by the site (untested).

## Key Shortcuts (Default Layout)

| Keys | Name | Action |
| --- | --- | --- |
| `Fn` + `R` | `2.4G` | Switch to 2.4 GHz |
| `Fn` + `Y` | `PAIR` | Start 30 s pairing window (while in 2.4 GHz) |
| `Fn` + `U` | `UNPR` | Erase 2.4 GHz bond on keyboard (while in 2.4 GHz) |
| `Fn` + `Q` / `W` / `E` | `BT1` / `BT2` / `BT3` | Switch back to Bluetooth |

## First-Time Pairing

1. Plug the Unifying receiver directly into the computer or an extension cable (avoid USB 3 hubs/docks, which interfere with 2.4 GHz).
2. Open <https://logiwebconnect.com/>, select the Unifying receiver, and start adding a device.
3. Press `Fn` + `R` on the keyboard. Fast blinking on the `LCTRL` LED indicates a 30 s pairing window. (If it does not blink, press `Fn` + `Y`.)
4. The keyboard appears as `MTKB60BLE`. Type a few letters if prompted to confirm.
5. `LCTRL` stays lit for 2 s when paired. Close the page.

## Everyday Use & LED Status

- Switch freely between `Fn` + `R` (2.4 GHz) and `Fn` + `Q`/`W`/`E` (BLE); all pairings are kept.
- If the receiver is missing, the keyboard retries for 60 s then stops; press any key to retry. Keystrokes while disconnected are buffered for up to 3 s.
- **Move to another receiver**: open pairing on the new receiver and press `Fn` + `Y` (the old bond stays until the new one succeeds).
- **Unpair completely**: press `Fn` + `U` in 2.4 GHz mode **and** remove `MTKB60BLE` from the receiver in Logi Web Connect.

| `LCTRL` LED | Meaning |
| --- | --- |
| Fast blink | Pairing open (30 s) |
| Solid 2 s | Connected |
| 3 slow blinks | Pairing failed or timed out |
| 2 blinks | 2.4 GHz bond cleared |

## Troubleshooting

| Problem | Action |
| --- | --- |
| Receiver not detected | Use Chrome/Edge, close other Logitech apps, replug receiver, reload page |
| Keyboard not found | Ensure website is scanning, press `Fn` + `Y` within 30 s, move closer |
| Receiver full | Unpair an unused device (6-slot limit) |
| Lag or dropped keys | Move receiver off USB 3 hub/dock via short extension |
| `Fn` + `R` does nothing | Reflash nRF51 image built with `ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1` |

## Build

```sh
make -C firmware/mtkb60ble/nrf51 clean all test ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1 RECEIVER=logitech
```

`RECEIVER=old` targets the legacy unencrypted dongle (untested on hardware). Flash instructions: [flashing.md](./flashing.md).

---

<details>
<summary>LLM Reference — 2.4 GHz User-Flow & Status Facts</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

- **Tested receiver**: Logitech Unifying `046d:c52b` (`bcdDevice 0x2411`, `RQR24.11`). Pairing and encrypted `0xD3` typing `[VERIFIED]` on hardware.
- **Security**: `RECEIVER=logitech` enforces encrypted `0xD3` keyboard reports only (no `0xC1` plaintext fallback). `RECEIVER=old` is unencrypted and `[UNVERIFIED]` on hardware.
- **Keymap -> UART**: `RF_24G` (`0x7E03`) sends `FD 05 00 ... FF`; `BT_PAIR` (`0x7E09`) sends `0x11`; `BT_UNPAIR` (`0x7E04`) sends `0x04` (wipes `0x3D000..0x3DFFF` only, leaving BLE bonds at `0x3C000..0x3CFFF` intact).
- **Protocol & module specs**: [rf24-protocol.md](./rf24-protocol.md), [common/codebase/rf24/rf24.md](../common/codebase/rf24/rf24.md).

</details>
