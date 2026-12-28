# DK6064 Battery & Power

Stock DK6064 firmware holds the MCU awake at `48 MHz` PLL for `~9 s` after every keypress and never puts the `MDBT40-P` radio into deep sleep (`~1–3 weeks` on `1000 mAh`). Dropping into `STOP` after `50 ms` idle on `16 MHz` HSI and sleeping the radio via pulse-wake + UART sleep extends estimated runtime to `~2–9 months` depending on daily usage.

## Model vs Observed Estimates (~1000 mAh, `~850 mAh` usable)

No series current has been measured yet; voltage-only readings on a `1400 mAh` pack (`> 6 h/day` heavy use, `3.992 -> 3.955 V` over `~4 d`, `-0.0093 V/day`) are converted with a rough Li-Po slope (`~0.86 V` per `100%` SoC, sensitivity `0.60–1.00 V`).

| Scenario | Source | Est. Avg Draw | Est. Runtime (~1000 mAh) | Stock Est. |
| --- | --- | --- | --- | --- |
| **Observed heavy (`> 6 h/day`)** | Log (`~4 d` span, `1400 mAh`) | `~13–22 mAh/day` (`~0.54–0.90 mA`) | **~1.3–2.2 mo** (`~39–66 d`, mid `~56 d`) | — |
| **4 h/day** | Model | `~3 mAh/day` | **~6–9 mo** (self-discharge limited; `~283 d` electrical) | `~22 d` |
| **8 h/day** | Model | `~7 mAh/day` | **~4 mo** (`~121–129 d`) | `~8 d` |
| **10 h heavy** | Model | `~15 mAh/day` | **~2 mo** (`~57–60 d`) | `~5 d` |

> [!WARNING]
> Always disconnect the battery for `>= 5 s` after any SWD session before testing idle drain, to clear debug-interface power latches.

---

<details>
<summary>LLM Reference — DK6064 Power Model, Voltage Logs & Optimization Backlog</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### Stock Firmware Power Bugs (`[VERIFIED]` disassembly)
1. Keeps MCU awake `~9 s` after keypress before STOP.
2. Keeps `16 MHz` HSE + `48 MHz` PLL + `OTG_FS` enabled on battery.
3. Never enters nRF51 deep sleep (`WK_PIN` stays active; stock radio keeps `P0.00` pull-up `~250 µA` + `P0.01` LOW output fight).
4. Leaves ~40 unused GPIOs pull-up/AF instead of Analog.

### Parametric Model (`Inference` — unmeasured)
| Parameter | Stock | Custom FW |
| --- | --- | --- |
| MCU awake | `13 mA` | `4.5 mA` (mostly `__WFI()` between ticks) |
| Awake share of use time | `60–100%` | `4–15%` |
| LED while awake | `2 mA` | `~0` (pulse-wake avoids `1.4 mA` `LCTRL` LED draw) |
| MCU STOP | `~35 µA` | `~15 µA` |
| nRF connected avg | `0.15–0.6 mA` | Same |
| nRF idle | Connected / advertising | `~5 µA` (`System OFF` after `300 s`) |
| Board base `Iq` | `50 µA` (`Unknown`) | Same |

- Typical 8 h/day custom breakdown (`~7 mAh/day`): MCU `2.9`, nRF `2.5`, board base `1.2`, STOP `0.4 mAh`.
- Board base sensitivity (8 h/day, `900 mAh` usable): `10 µA` -> `148 d`, `50 µA` -> `128 d`, `200 µA` -> `84 d`, `1 mA` -> `30 d`.

### Observed Voltage Readings (`1400 mAh` pack, `[UNVERIFIED]` as current)
| Span | Battery V | Condition | Result |
| --- | --- | --- | --- |
| Post-SWD (no POR) | `4.013 -> 3.958` | SWD detached without POR, then 5 s battery POR in 2.4G mode (disturbed by USB/SWD) | `-0.055 V` vs pre-POR; invalid/disturbed run |
| Active use (`~4 d`) | `3.992 -> 3.955` | Progressive-idle FW (`T1a/T1b/T2`), daily active use `> 6 h/day` (USB/POR/rest unrecorded) | `-0.037 V` (`~-0.0093 V/day` -> `~13–22 mAh/day` `Inference`; `[UNVERIFIED]`) |

- Valid drain benchmark still requires: full charge, 5 s battery POR with probe removed, fixed-time resting readings, and series ammeter/PPK2 check.

### Optimization Backlog
| ID | Item | Status |
| --- | --- | --- |
| P1 | Measure series battery current per state (active, light STOP, deep sleep, soft-lock, MCU in reset) | Needs hardware |
| P2 | Test `8 MHz` AHB on battery (recompute `USART1 BRR`), gate unused clocks / flash sleep | Planned |
| P3 | Evaluate `deep_sleep_sec` `300 -> 60–120 s` after verifying first-key wake delivery | Planned |
| P4 | Identify always-on board loads (LDO, charger, `PB0` external source) | PCB inspection |
| P5 | Evaluate `light_stop_ms` `50 -> 20–30 ms` after P1 | Pending P1 |
| P6 | Buffer first key after deep sleep until nRF reconnects (replace fixed 20 ms wait) | UX |
| P7 | Confirm battery pack PCM protection | Safety |
| P8 | Custom nRF51822 firmware (`BOARD_WK_PULSE=1`, `P0.00 NOPULL`, `P0.01` disconnected) | Done (current unmeasured) |

</details>
