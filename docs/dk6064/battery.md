# DK6064 Battery Life

> **Estimates only.** No current has been measured yet. Numbers come from datasheet-class values and the firmware behaviour; the board's own quiescent current (regulator, charger, battery divider) is unknown and matters a lot.

## Estimated runtime with a 1000 mAh pack (≈ 900 mAh usable)

| Usage | Stock firmware | Custom firmware 0.4.0_cfw | Gain |
| --- | --- | --- | --- |
| Light — 4 h/day | ≈ 3 weeks | ≈ 9–10 months (self-discharge limits real life to ~6–9 months) | ~14× |
| Typical — 8 h/day | ≈ 8 days | ≈ 4 months | ~16× |
| Heavy — 10 h/day continuous typing | ≈ 5 days | ≈ 2 months | ~11× |
| Continuous use until empty | ≈ 60 h | ≈ 1 100 h | |

## Assumptions

| Item | Stock | Custom 0.4.0_cfw |
| --- | --- | --- |
| MCU while awake | ≈ 13 mA (48 MHz, HSE + PLL + USB block) | ≈ 4.5 mA (16 MHz HSI; conservative) |
| Share of use time awake | 60–100 % (sleeps only after ~9 s idle) | 4–15 % (sleeps 50 ms after the last key) |
| LED while awake | ≈ 2 mA | ≈ 0 |
| MCU in STOP | ≈ 15 µA + pin leakage | ≈ 15 µA |
| Radio connected | 0.15–0.6 mA (unknown connection interval) | same |
| Radio when idle | stays connected / advertising | asleep after 300 s (≈ 5 µA, unknown) |
| Board quiescent | 50 µA (unknown) | same |

Typical day (8 h use): stock ≈ 111 mAh (MCU 88, LED 14, radio 7, board 2); custom ≈ 7 mAh (MCU 2.9, radio 2.5, board 1.2, STOP 0.4).

Board quiescent sensitivity (typical day, custom firmware): 10 µA → ~148 days, 50 µA → ~128 days, 200 µA → ~84 days, 1 mA → ~30 days.

## How to measure

Put an ammeter (or Nordic PPK2 / INA219) in series with the battery, USB unplugged, and record:

1. Typing continuously, idle for 1 s, idle 1 min, idle > 5 min (deep sleep), Soft-Lock.
2. The same with the stock firmware.
3. Board quiescent: MCU held in reset (or bootloader idle) to see the always-on load.

## Optimisation backlog

| Item | Gain | Status |
| --- | --- | --- |
| Measure every state (above) | Turns estimates into facts | Needs an ammeter |
| Run the MCU at 8 MHz on battery, gate unused clocks | MCU awake share −30…50 % | Planned (needs Bluetooth regression test) |
| Shorter deep-sleep timeout (60–120 s) | Less radio-connected idle time | After checking the first key after wake is not lost |
| Find always-on board loads (regulator, charger, divider) | Up to 2–4× when mostly idle | Needs PCB inspection |
| Shorter light-STOP delay (20–30 ms) | Small | After measurement |
| Replace the nRF51822 firmware | Could halve the radio share | **Not recommended**: the stock radio firmware is read-protected and would be lost |
