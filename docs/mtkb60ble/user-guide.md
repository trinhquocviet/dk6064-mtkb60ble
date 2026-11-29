# MTKB60BLE User Guide (custom firmware)

## Connection modes

- Switching is automatic: cable plugged in = USB, unplugged = Bluetooth.
- `Fn + R` (`MODE`) toggles USB / Bluetooth while the cable is plugged in, so you can type wirelessly while charging.
- In USB mode and in Soft-Lock the Bluetooth module is put to sleep and stops advertising. Known issue: locking while in Bluetooth mode with the cable plugged in leaves the module advertising.

## Keymap

| Layer | Keys |
| --- | --- |
| 0 | Same as the stock keymap; bottom row `Ctrl, Win/Cmd, Alt/Opt`; `Caps` held = layer 1; `Fn` held = layer 1 |

| Shortcut (layer 1) | Function |
| --- | --- |
| `Fn + 1` … `Fn + =` | F1 … F12 |
| `Fn + U` | 2.4 GHz |
| `Fn + I` / `O` / `P` | Bluetooth channel 1 / 2 / 3 |
| `Fn + Tab` | Unpair current channel |
| `Fn + R` | Toggle USB / Bluetooth |
| `Fn + Caps Lock` | Soft-Lock (travel lock) |
| `Fn + W` / `A` / `S` / `D` | Arrow keys (up, left, down, right) |
| `Fn + Z` | Battery check |
| `Fn + /` | Enter the bootloader |

Custom keys keep the stock positions in Vial (`BLE1`, `BLE2`, `BLE3`, `2.4G`, `BLEDel`, reserved, `LOCK`, battery), so stock keymaps and `.vil` files keep their meaning. The reserved slot (stock `RADIO_DFU`) does nothing. Extra keys are appended in the Vial **User** tab: mode toggle, pair (not yet verified), Mission Control, Launchpad, Spotlight, Dictation, Do Not Disturb, Lock Screen, Screenshot.

The only defaults that differ from stock are `Fn + Left Shift` (now transparent) and `Fn + R` (mode toggle).

## Soft-Lock

Press `Fn + Caps Lock` to lock. Unlock by holding `Space` and tapping `U`. Plugging in USB also unlocks. It prevents accidental key presses; it is not a security feature.

## LEDs

| LED | Meaning |
| --- | --- |
| ESC | On in USB mode; blinks for battery check |
| Caps Lock | Caps Lock state |
| Left Ctrl | Driven by the Bluetooth module: blinks while it advertises |

## Battery warning

The board cannot measure a battery percentage. It reports a coarse level to the computer over Bluetooth:

| Level shown | Meaning | `Fn + Z` ESC blink |
| --- | --- | --- |
| 100 % | OK | 1 long |
| 15 % | Low | 5 fast |
| 5 % | Critical | 5 fast |

Readings are taken at boot, every 60 s while awake on Bluetooth, on `Fn + Z`, and with `mtkb60ble_cli.py battery`. While USB is plugged in the battery is charging (the charger has its own LED).

## Wake-up behaviour

- Light sleep: wakes on any key or incoming radio data. A USB plug-in is detected within about 2 s.
- Deep sleep (after 5 minutes idle) and Soft-Lock: a USB plug-in is detected within 100 ms.
- The first settings save after flashing can pause the keyboard for up to about 0.8 s.
