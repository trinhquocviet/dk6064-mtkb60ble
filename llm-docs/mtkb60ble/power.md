# MTKB60BLE — Power Estimate

Status tags: **[VERIFIED]**, **[UNVERIFIED]**, **Inference**. Nothing below is a current measurement yet.

## 1. Inputs
| Item | Value | Source |
| --- | --- | --- |
| Battery | LiPo `3229110`, 1800 mAh, 3.7 V, 6.66 Wh; usable ~1620 mAh (90 %) | pack label |
| Charger | TP4056 (battery-side leakage ~2–6 µA, datasheet class) | inspection / Inference |
| 3.3 V regulator | Low-dropout type: VDDA = 3.30 V with battery at 3.68 V (multimeter) => dropout < 0.4 V, so not an AMS1117 (~5 mA Iq). Assume XC6206/ME6211 class, Iq 1–40 µA | [VERIFIED VDDA] / Inference |
| STM32 awake (16 MHz HSI, VOS3, WFI between scans) | ~4.5 mA | [../platform.md](../platform.md), Inference |
| STM32 Light STOP (LPDS+FPDS, GPIO analog) | ~15 µA + 2 s RTC VBUS tick (~0.2 µA avg) | Inference |
| nRF51822 connected (unknown interval) | 0.15–0.6 mA, use 0.35 | Inference |
| nRF51822 advertising | 0.1–0.6 mA (interval Unknown) | Inference |
| LCTRL LED (driven by nRF, blinks while advertising) | ~2–5 mA when lit × duty 10–50 % => 0.2–2.5 mA | Inference |
| nRF asleep (WK HIGH->LOW edge) | ~3–10 µA | Inference; sleep itself [VERIFIED] (LED stops) |
| Board base (LDO Iq + TP4056 + leakage) | 10–50 µA, use 30 | Inference |
| Battery voltage slope 3.75–3.85 V | ~0.25–0.35 mV per mAh (≈ 50 mV per 10 % SoC) | LiPo curve, Inference |

## 2. Firmware behaviour on battery (what draws when)
- Typing: STM32 awake only while keys/debounce/tap/LED blink are active, else Light STOP after **50 ms**; nRF connected.
- Idle 300 s (`deep_sleep_sec`): WK LOW -> nRF sleeps (stops advertising/connection), STM32 STOP; first key wakes both.
- Soft-Lock: same as deep sleep, only `Space+U`/USB wakes.
- USB plugged: battery charges; MCU at 48 MHz from USB, nRF asleep (WK pulse at USB boot).
- Not reachable from STM32: nRF advertising interval, nRF LED.

## 3. Estimates (custom firmware, 1620 mAh usable)
| Profile | STM32 | nRF | LED | Idle / base | Total / day | Runtime |
| --- | --- | --- | --- | --- | --- | --- |
| 4 h/day typing, connected | 4 h × (10 % × 4.5 mA + 15 µA) = 1.9 mAh | 4 h × 0.35 = 1.4 mAh | ~0 | 20 h deep 0.4 + base 0.7 | **~4.4 mAh** | ~1 year (self-discharge 2–3 %/month caps it at ~6–9 months) |
| 8 h/day typing | 3.7 mAh | 2.8 mAh | ~0 | 0.3 + 0.7 | **~7.5 mAh** | **~215 days** (~5–7 months real) |
| 10 h/day heavy (15 % awake) | 6.9 mAh | 3.5 mAh | ~0 | 0.3 + 0.7 | **~11.4 mAh** | **~140 days** |
| Advertising only, deep sleep disabled | 24 h × 15 µA = 0.4 mAh | 2.4–14 mAh | 5–60 mAh | 0.7 | **~9–75 mAh** | 3 weeks – 6 months (LED dominates) |
| Deep sleep / Soft-Lock only | 0.4 mAh | 0.1–0.2 mAh | 0 | 0.7 | **~1.2 mAh** | years (self-discharge limited) |

- Dominant unknowns: **nRF connected current** and **board base**. (nRF sleep in deep sleep on battery is [VERIFIED] 2026-11-28.) If WK LOW did *not* fully sleep the nRF (it keeps advertising, as seen when locking from MODE-BLE with cable), idle cost becomes ~0.5–3 mA => 12–70 mAh/day and runtime drops to 1–4 months. This is the most important thing to measure.
- Stock firmware for comparison: 60 MHz PLL for 8 s after every key (60 s with Caps on, ~15 mA), STOP without FPDS (~40 µA), GPIO pull-ups: roughly 5–15× more MCU energy while typing.

## 4. Voltage-test method & findings
- Raw measurement log is local (`temp/private/`).
- [VERIFIED 2026-11-28] ~5 min after unplugging, LCTRL LED off and keyboard not discoverable => deep sleep puts nRF to sleep on battery.
- First idle test (~8.5 h, started right after charging): ΔV ≈ −11 mV, most likely post-charge relaxation => upper bound only, not a consumption figure. Second interval pending: expect < ~5 mV/day.
- Δ mAh ≈ ΔV / 0.3 mV (±50 %). Short voltage tests cannot separate consumption from relaxation (20–50 mV over hours): rest cell >= 1–2 h before V0 and run 24–72 h, or measure current in series (preferred).
- Worst-case advertising test: `mtkb60ble_cli.py set-power --light-ms 50 --deep-sec 0 --wake-ms 20 --led-flags 7`, host Bluetooth off; restore `--deep-sec 300`.
- Idle estimate (deep sleep ~50 µA total, [UNVERIFIED]): ~1.2 mAh/day; LiPo self-discharge (~2–3 %/month) dominates.
