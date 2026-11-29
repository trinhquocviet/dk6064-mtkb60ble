# Using MTKB60BLE with usevia.app (VIA)

`MTKB60BLE 1.0.3_cfw` uses **Vial protocol 6** and includes a **host-mode switch** (`HOST_VIAL` / `HOST_VIA`, persisted in NV) so it works with both Vial (`0x0009`) and the latest `usevia.app` (**VIA protocol 13**, V3 definition).

> [!NOTE]
> Close Vial desktop/web before opening `usevia.app` — both tools access the same Raw HID interface (`0xFF60 / 0x61`).

## Switch to VIA mode and sideload V3 (`1.0.3_cfw`)

1. Switch the keyboard to **VIA mode** using either:
   - The `HOST_TOG` (`USER17`) custom keycode (ESC LED blinks **2 times** for VIA, **1 time** for Vial), or
   - CLI: `python3 scripts/mtkb60ble/mtkb60ble_cli.py host via`
2. Open [usevia.app](https://usevia.app/) in Chrome or Edge.
3. Go to **Settings** and enable **Show Design tab** (keep **Use V2 definitions** **disabled**).
4. In the **Design** tab, load [`firmware/mtkb60ble/via/mtkb60ble.via-v3.json`](../../firmware/mtkb60ble/via/mtkb60ble.via-v3.json).
5. Switch to the **Configure** tab and authorise `MTKB60BLE`.
6. Remap keys across all 5 layers, verify custom key names (`USER00`–`USER17`) and layout options, and test keys in the **Test** tab.

## Switch back to Vial

Vial requires VIA protocol `9` and shows `"Unsupported protocol version"` while the keyboard is in VIA mode. Press `HOST_TOG` (ESC LED blinks **1 time**) or run:

```bash
python3 scripts/mtkb60ble/mtkb60ble_cli.py host vial
```
