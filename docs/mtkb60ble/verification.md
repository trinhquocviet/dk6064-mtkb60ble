# MTKB60BLE Verification Status

Last updated 2026-11-28.

## Verified on hardware

- Flash with the CLI through the bootloader, and re-flash over the custom firmware.
- Boot with CRC self-check, no faults recorded.
- USB typing.
- Vial: connects, remapping persists across restarts.
- LEDs: ESC = `PC11`, Caps Lock = `PB8`.
- Soft-Lock with `Space + U` unlock.
- Radio sleeps in USB mode, and in deep sleep on battery.
- `PB0` is tied to ground (no battery divider).

## Open

| Test | Pass criteria |
| --- | --- |
| Full key matrix | No ghost or missing keys; confirm the physical Backspace column (`(0,13)` or `(0,14)`) |
| Bluetooth channels 1–3 and 2.4 GHz on battery | Typing works; unplug / replug switches modes |
| Replug latency | ≤ 2.1 s from light sleep, < 100 ms from deep sleep and Soft-Lock |
| Caps Lock sync in light sleep | LED follows the host without a key press |
| Light and deep sleep | Counters increase, no spurious wakes, first key not lost |
| Low-battery thresholds | Compared with battery voltage during a real discharge |
| Rollback | Stock settings survive a trial boot with no save; full round trip works |
| Pair key | Behaviour of the radio module confirmed |
| Current measurement | All power states measured |

## Known issue

Locking while in Bluetooth mode with the cable plugged in leaves the radio advertising. One attempted fix did not work on hardware and was reverted; the cause is unknown.
