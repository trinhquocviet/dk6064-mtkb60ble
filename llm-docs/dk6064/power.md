# DK6064 — Power Analysis

## Stock firmware power bugs (disassembly) [VERIFIED]
1. ~9 s idle before STOP (MCU awake almost the whole time while typing).
2. HSE 16 MHz + PLL 48 MHz + OTG_FS kept on battery.
3. No deep sleep: never drives `WK_PIN` LOW on long idle.
4. ~40 unused GPIOs left pull-up/AF instead of analog.

## Estimate model (Inference — nothing measured)
| Parameter | Stock | Custom 0.4.0_cfw |
| --- | --- | --- |
| MCU awake | 13 mA | 4.5 mA (conservative; awake time is mostly WFI sleep) |
| Awake share of use time | 60–100 % | 4–15 % |
| LED while awake | 2 mA | ~0 |
| MCU STOP | 15 µA + 20 µA leakage | 15 µA |
| nRF connected avg | 0.15–0.6 mA | same |
| nRF idle | connected/advertising | 5 µA after 300 s |
| Board base | 50 µA (Unknown) | same |
| Usable capacity | 900 of 1000 mAh | |

| Profile | Stock | Custom | Gain |
| --- | --- | --- | --- |
| 4 h/day | 42 mAh/day, ~22 d | 3 mAh/day, ~295 d (self-discharge caps ~6–9 months) | 14× |
| 8 h/day | 111 mAh/day, ~8 d | 7 mAh/day, ~128 d | 16× |
| 10 h heavy | 166 mAh/day, ~5 d | 15 mAh/day, ~61 d | 11× |
- Typical custom day: MCU 2.9, nRF 2.5, base 1.2, STOP 0.4 mAh -> dominated by nRF + board base.
- Base sensitivity (8 h/day custom): 10 µA 148 d, 50 µA 128 d, 200 µA 84 d, 1 mA 30 d.

## Backlog
| ID | Item | Status |
| --- | --- | --- |
| P1 | Measure battery current per state (ammeter/PPK2/INA219 in series; typing, light STOP, deep, soft-lock; stock vs custom; board base with MCU in reset) | needs hardware |
| P2 | 8 MHz AHB on battery (recompute USART1 BRR), gate unused clocks / flash sleep in Sleep mode | planned, needs BLE regression test |
| P3 | `deep_sleep_sec` 300 -> 60–120 s | after verifying first key after deep wake is delivered |
| P4 | Identify always-on board loads (LDO, charger, battery divider) | PCB inspection |
| P5 | `light_stop_ms` 50 -> 20–30 ms | after P1 |
| P6 | Buffer first key after deep sleep until nRF reconnects (instead of fixed 20 ms) | UX |
| P7 | Confirm battery pack has PCM (no MCU ADC monitoring) | safety |
| P8 | Custom nRF51822 firmware | **rejected**: read-protected stock radio fw would be lost |
