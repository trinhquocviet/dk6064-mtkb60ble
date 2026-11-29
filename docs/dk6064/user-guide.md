# DK6064 User Guide (custom firmware 0.4.0_cfw)

## Connection modes

- **USB**: plugging in the cable switches to USB automatically.
- **Bluetooth / 2.4 GHz**: unplugging switches to wireless (battery switch must be ON).
- **Manual toggle**: `Fn + R` switches USB ↔ wireless while the cable is plugged in.
- **Full power cycle**: unplug USB and turn the battery switch OFF.

## Default Fn layer

All wireless and lock functions are named keys in Vial (tab **User**) and can be moved to any position.

| Shortcut | Vial key | Function |
| --- | --- | --- |
| `Fn + I` / `O` / `P` | BT1 / BT2 / BT3 | Switch Bluetooth channel 1 / 2 / 3 |
| `Fn + U` | 2.4G | Switch to the 2.4 GHz receiver |
| `Fn + R` | Mode | Toggle USB / wireless |
| `Fn + ,` | Unpair | Delete the bond of the current Bluetooth channel |
| `Fn + .` | Pair | Re-advertise / pair (Bluetooth only) |
| `Fn + Left Shift` | Batt | Report battery level to the host (Bluetooth only) |
| `Fn + Caps Lock` | Soft Lock | Travel lock (see below) |
| `Fn + Enter` | `QK_BOOT` | Enter the TinyUF2 bootloader |
| `Fn + 1` … `Fn + =` | F1 … F12 | Function keys |
| `Fn + Esc` | `` ` `` | Grave / tilde |
| `Fn + Backspace` | Pause | On macOS, Pause acts as brightness up |
| `Fn +` key right of Backspace (split layout) | Print Screen | |

Layers 2–4 are empty and free for your own layout.

## Soft-Lock (travel lock)

1. Press `Fn + Caps Lock`. The ESC LED blinks twice and the keyboard and radio go to sleep.
2. To unlock, **hold `Space`, then tap `U`**. Combinations with `H` or `J`, or more than three keys at once, are ignored, so keys pressed inside a bag do not unlock it.
3. Plugging in USB always unlocks.

With USB plugged in, Soft-Lock only stops typing (Vial and the CLI keep working). Soft-Lock prevents accidental key presses and saves battery; it is **not** a security feature.

## macOS keys

There is no separate macOS or Windows mode; you assign macOS functions yourself in Vial.

1. Open Vial, select a layer and key position (for example Layer 1, `Fn + 3`).
2. Open the **User** tab and pick a key:

| Vial label | Function |
| --- | --- |
| Mission Ctrl | Mission Control |
| Launch pad | Launchpad |
| Spot light | Spotlight |
| Dicta tion | Dictation |
| Do Not Disturb | Toggle Do Not Disturb (Focus) |
| Lock Screen | `Ctrl + Cmd + Q` |
| Screen shot | `Shift + Cmd + 5` |

Standard Vial keys (tab **App, Media and Mouse**) cover the rest of the Apple function row: Brightness Up/Down, Previous/Play/Next, Mute, Volume Up/Down, Eject. If the brightness keys do nothing, use `F14` / `F15` (or Scroll Lock / Pause) instead.

Notes:
- Confirmed on macOS over USB: all macOS keys above plus Eject. Not yet verified over Bluetooth.
- Use **Mute / Volume** from the media tab; the keyboard-page variants (`KC__MUTE`, `KC__VOLUP`, `KC__VOLDOWN`) are ignored by macOS.
- Mouse keys shown in Vial are not supported.
- The first time the keyboard runs on a new Mac, macOS asks **"Allow accessory to connect?"** — click Allow.

## Layout options (Vial)

Split Backspace, ISO Enter, Split Spaces, Left Shift / Right Block, Right Mods 5 key. With ISO options the extra keys send `#~` (left of Enter) and `\|` / `<>` (right of the short Left Shift).
