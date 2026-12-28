# MTKB60BLE Battery & Power

Target endurance is **6 months (180 days)** on a `1400–1800 mAh` Li-Po pack (`<= 240 µA` average). Stock firmware drains rapidly by holding `60 MHz` PLL awake for `8–60 s` after each keypress, leaving Flash powered in STOP, keeping GPIO pull-ups active, and failing to enter nRF51 `System OFF`.

## 6-State / 5-Tier Power State Machine

```mermaid
stateDiagram-v2
  [*] --> USB_ACTIVE : PC10 VBUS HIGH
  [*] --> BLE_ACTIVE : Battery only
  USB_ACTIVE --> USB_SUSPENDED : Host USB suspend (AUTO/FORCE_USB)
  USB_SUSPENDED --> USB_ACTIVE : Key remote-wake or EXTI18 resume
  USB_ACTIVE --> BLE_ACTIVE : Unplug USB or FORCE_BLE
  BLE_ACTIVE --> USB_ACTIVE : Plug USB (AUTO/FORCE_USB)
  BLE_ACTIVE --> BLE_LIGHT_STOP : 50 ms idle (T1, PA15 HIGH)
  BLE_LIGHT_STOP --> BLE_ACTIVE : Key EXTI1..5 (instant)
  BLE_LIGHT_STOP --> BLE_DEEP_SLEEP : 300 s idle (T2, PA15 LOW)
  BLE_DEEP_SLEEP --> BLE_ACTIVE : Key EXTI1..5 (32-ev FIFO)
  BLE_ACTIVE --> SOFT_LOCK : LOCK_KB (T3, PA15 LOW)
  USB_ACTIVE --> SOFT_LOCK : LOCK_KB (T3, PA15 LOW)
  SOFT_LOCK --> BLE_ACTIVE : Space+U held 3 s
  SOFT_LOCK --> USB_ACTIVE : USB plug (PC10 rising)
```

| Tier | Entry Condition | STM32 | `nRF51822` (`PA15`) | Target Draw |
| --- | --- | --- | --- | --- |
| **T0 Active** | Keypress, debounce, tap-hold, or LED blink | `16 MHz` HSI VOS3 (battery) / `48 MHz` PLL (USB), `__WFI()` | `PA15` HIGH (wireless) / LOW (USB) | `~4.5 mA` MCU burst |
| **T0s USB Suspend** | Host USB suspend (`AUTO`/`FORCE_USB`) | `16 MHz` HSI + `STOP`, `EXTI18` + matrix remote wake | `PA15` LOW (asleep) | `<= 300 µA` 3.3 V rail |
| **T1 Light STOP** | `50 ms` idle (`0` keys held) | `STOP (LPDS \| FPDS \| LPLVDS)`, unused pins Analog | `PA15` stays HIGH (link warm) | `~15 µA` STM32 + `~150–600 µA` nRF |
| **T2 Deep Sleep** | `300 s` idle (`deep_sleep_sec` default) | `STOP`, `USART1` gated, `EXTI10 -> PC10` rising | `PA15` `HIGH->LOW` -> `System OFF` | `<= 50 µA` total target |
| **T3 Soft-Lock** | `SOFT_LOCK` key | Same as T2 (wakes on `Space+U` 3 s or USB plug) | `PA15` `HIGH->LOW` -> `System OFF` | `<= 50 µA` total target |

## Measured Standby Results & ~1000 mAh Estimates

Open-circuit multimeter voltage readings at the battery connector (USB-C and SWD probe removed, pack estimated `~3000 mAh`, `[UNVERIFIED]` capacity). Voltage alone cannot prove exact microampere current on a flat Li-Po curve; series current measurement is still pending.

- **Pre-fix / SWD debug-latched leak**: `-0.0315 V/day` (`~4–5 mA` inferred) -> fixed by custom nRF51 firmware + 5 s battery power cycle after SWD.
- **Clean post-POR standby**: Run 1 (`~4.89 d`) `4.001 -> 4.001 V` (`0.000 V`); Run 2 (`~8.99 d`) `4.000 -> 3.992 V` (`-0.008 V`, `~-0.00089 V/day`; latest `3.93 d` window `-0.00153 V/day`). All well under the `< 0.005 V/day` threshold.

### Estimated Runtime on ~1000 mAh (`~850 mAh` usable, `Inference`)

Standby rows scale observed voltage slopes using a rough Li-Po slope (`~0.86 V` per `100%` SoC, sensitivity `0.60–1.00 V`); active rows use the `300 s` Deep Sleep parametric model.

| Scenario | Source | Est. Avg Draw | Est. Runtime (~1000 mAh) | Note |
| --- | --- | --- | --- | --- |
| **Standby (Run 2, `~9.0 d`)** | Log (`-0.00089 V/day`) | `~0.89–1.48 mAh/day` (`~37–62 µA`, `~0.09–0.15%/d`) | **~12–18+ mo** (self-discharge limited; `~573–956 d` electrical) | Equivalent to `~2.7–4.5 mAh/day` on `~3000 mAh` pack |
| **Standby (recent `~3.9 d`)** | Log (`-0.00153 V/day`) | `~1.53–2.54 mAh/day` (`~64–106 µA`, `~0.15–0.25%/d`) | **~11–18 mo** (`~334–557 d`, midpoint `~479 d`) | Monitor next reading or measure series current |
| **Light (`15 min/day`)** | Model (`300 s` hold) | `~2.55 mAh/day` (`~106 µA`) | **~10–11 mo** (`~314–353 d`) | `800–900 mAh` usable range |
| **Standard (`30 min/day`)** | Model (`300 s` hold) | `~3.79 mAh/day` (`~158 µA`) | **~7–8 mo** (`~211–237 d`) | `800–900 mAh` usable range |
| **Heavy (`60 min/day`)** | Model (`300 s` hold) | `~6.48 mAh/day` (`~270 µA`) | **~4–4.5 mo** (`~123–139 d`) | `800–900 mAh` usable range |
| **Pre-fix / debug-latched leak** | Log (`-0.0315 V/day`) | `~95–158 mAh/day` (`~3.9–6.6 mA`) | **~5–9 d** | Fixed by custom nRF51 FW + battery POR |

> [!WARNING]
> Always unplug the battery for at least `5 s` after any SWD session to clear debug-interface power latches (`~4–5 mA` idle leak).

---

<details>
<summary>LLM Reference — MTKB60BLE Power Architecture, Duty Model & Voltage Logs</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### 1. Battery Budget & Parametric Duty-Cycle Model
- **Target**: 180 days (`4,320 h`) on `1400 mAh` (`~896 mAh` derated -> `<= 5.0 mAh/day` / `<= 207 µA`) or `1800 mAh` (`~1152 mAh` derated -> `<= 6.4 mAh/day` / `<= 267 µA`); practical average ceiling `<= 240–265 µA`.
- **Formula**: `mAh/day = t_typing * (d_mcu * I_mcu + I_nrf_tx) + bursts * (deep_sleep_sec / 3600 * I_T1) + bursts_reconn * (I_adv * t_reconnect / 3600) + t_T2 * I_T2`
  - Baseline assumptions (`Inference`): `d_mcu = 0.20`, `I_mcu = 4.5 mA`, `I_nrf_tx = 0.80 mA` (`I_typing_eff ~1.7 mA`), `I_T1 = 0.40 mA`, `I_adv = 2.5 mA`, `t_reconnect = 1.0 s` (`0.0007 mAh/reconn`), `I_T2 = 0.05 mA`.
  - Break-even (`60 s` vs `300 s`): energy favors shorter hold (`0.40 mA * 240 s = 96 mA·s >> 2.5 mA·s`), but keep `deep_sleep_sec = 300 s` default until `t_reconnect <= 500 ms` is verified.
- **Model table (`300 s` / `60 s`)**:
  - Light (30 bursts, 15 min/day): `2.55` / `1.85 mAh/day` (`~459` / `~333 mAh` over 180 d).
  - Standard (60 bursts, 30 min/day): `3.79` / `2.39 mAh/day` (`~682` / `~430 mAh` over 180 d).
  - Heavy (120 bursts, 60 min/day): `6.48` / `3.68 mAh/day` (`~1166` / `~662 mAh` over 180 d).
- **Board baseline**: `TP4056` charger `[VERIFIED]` (`~2–6 µA` leakage `Inference`); 3.3 V LDO regulates `3.30 V` at `3.68 V` battery `[VERIFIED]` (`XC6206`/`ME6211` class, exact IC `Unknown`).

### 2. Tier Wake Sources & Guards
| Tier | STM32 Config | `nRF51822` (`PA15`) | Wake Sources | Guards |
| --- | --- | --- | --- | --- |
| **T0** | `16 MHz` HSI VOS3 (batt) / `48 MHz` PLL VOS3 (USB), `__WFI()` | HIGH (wireless) / LOW (USB) | SysTick, `USART1`, matrix | `5 s` progress watchdog (all-keys-up); `10 min` stuck-key `25 Hz` RTC poll |
| **T0s** | `16 MHz` HSI + `STOP`, USB PHY suspended (D+ pull-up on) | LOW (`AUTO`/`FORCE_USB`; `FORCE_BLE` stays in BLE) | Matrix `EXTI1..5` (`tud_remote_wakeup`), `EXTI18` | `<= 300 µA` 3.3 V rail |
| **T1** | `STOP (LPDS \| FPDS \| LPLVDS)`, unused pins Analog (`PA7,PA8,PC9,PD2`), cols HIGH + rows pull-down | HIGH | Matrix `EXTI1..5`, `EXTI10 -> PC10` rising (`< 100 ms` USB wake; STOP-window Caps frames lost) | `50 ms` idle entry |
| **T2** | Same as T1 + `USART1`/SysTick gated | `HIGH->LOW` -> `sd_power_system_off()` | Matrix `EXTI1..5` (32-event FIFO), `EXTI10 -> PC10` rising | `300 s` default (`deep_sleep_sec`) |
| **T3** | Same as T2 | `HIGH->LOW` -> `sd_power_system_off()` | `Space + U` held `3000 ms` continuous or `PC10` rising | Blocks output/actions |

### 3. Root Causes Fixed (`[VERIFIED]`)
1. **Stock nRF51 `sleep_enter` (`0x25224`)**: wrote `POWER->SYSTEMOFF` (`0x40000500`) directly under S130 MPU (HardFault loop `~4–5 mA` `Inference`), left `UART0` active (`~1–1.5 mA`), kept `P0.00` internal pull-up (`~254 µA` contention vs `PA15` LOW), and delayed `180 s`/`1800 s`. Fixed in custom nRF51 firmware (`sd_power_system_off()`, UART idle suspend, `P0.00` `NOPULL`).
2. **STM32 `DBGMCU_CR` latch**: SWD attaches leave `DBGMCU_CR = 0x7` (`~2.5–4 mA` in STOP) until battery POR. Fixed by clearing `DBGMCU->CR` at boot in release builds and requiring a 5 s battery POR after SWD.
3. **Battery estimation**: `PB0` is grounded `[VERIFIED]`; `VDDA` (`ADC1_IN17` `VREFINT`) stays at `3.30 V` until LDO dropout (`< ~3.4 V`), so RTC state-time coulomb counting tracks usage and `VREFINT` (`TSVREFE` cleared after burst, 3-sample streak) anchors empty/crit.

### 4. Standby Voltage Log (`~3000 mAh` est. pack `[UNVERIFIED]`)
| Span | Battery V | Condition | Result |
| --- | --- | --- | --- |
| Post-charge (~21 h) | `4.19 -> 4.14` | Post-charge relaxation | Real baseline `4.14 V` |
| Pre-fix (~6.12 d) | `4.14 -> 3.947` | Stock nRF51 firmware | `-0.0315 V/day` (`~4.6 mA` leak `Inference`) |
| Post-SWD (~1.45 d) | `4.043 -> 3.988` | SWD detached without battery POR | `-0.0379 V/day` (`~4–5 mA` debug latch; invalid test) |
| Run 1 (~4.89 d) | `4.001 -> 4.001` | Clean post-POR standby (2.4G then BLE) | `0.000 V` cumulative (LED wake sag `3.988 V`, recovers to `4.002 V`) |
| Run 2 (~8.99 d) | `4.000 -> 3.992` | Clean post-POR standby (intermediate: `~2 d` `3.999 V`, `~5.06 d` `3.998 V`, final `~3.93 d` window `3.998 -> 3.992 V`) | `-0.008 V` cumulative (`-0.00089 V/day`; final `~3.93 d` window `-0.00153 V/day`) |

### 5. Hardware Reuse Gate
- **Rank 1 (Active)**: `STM32F401RBT6` + `"TNT-BT M V2"` (`nRF51822`) with custom firmware on both chips.
- **Rank 2 (Fallback)**: Keep STM32, replace radio module with `nRF54L15`/`nRF52832` interposer only if series current exceeds budget.
- **Rank 3 (Redesign)**: Full PCB redesign only if STM32/bootloader becomes unusable.

</details>
