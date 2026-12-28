# DK6064 Firmware Design

DK6064 shares the core STM32, nRF51, and 2.4 GHz modules in `firmware/common/` with MTKB60BLE, adding board-specific pins, TinyUF2 configuration, and pulse-wake radio control in `firmware/dk6064/`.

> [!CAUTION]
> Never flash an MTKB60BLE nRF51 image onto DK6064. Radio UART TX/RX are swapped (`P0.11`/`P0.09` vs `P0.09`/`P0.11`), which causes bus contention.

## Architecture Layout

```text
firmware/
├── common/
│   ├── stm32/          # Shared app/*, hal/* (except bootloader.c), keyboard/* (except keymap_default.h), protocol/*, main.c
│   ├── nrf51/          # Shared S130 BLE app, 4 KB USB radio loader, linker script, radio.mk
│   └── rf24/           # Shared Unifying + legacy 2.4 GHz ESB core
└── dk6064/
    ├── stm32/          # board.h, hal/bootloader.c, keymap_default.h, stm32f401rb_tinyuf2.ld, dk6064.vial.json, tests/
    └── nrf51/          # board_nrf51.h (TX 11 / RX 9 / BOARD_WK_PULSE=1), config.mk (2.4G on by default), tests/
```

Full symbol-level docs live in [docs/dk6064/codebase/README.md](./codebase/README.md) and [docs/common/codebase/README.md](../common/codebase/README.md).

## Key Differences vs MTKB60BLE

| Area | MTKB60BLE | DK6064 |
| --- | --- | --- |
| **Bootloader** | Plum UF2 (`0xABCDF401`), magic `0xC220B134` @ `0x2000FC00`, `_estack <= 0x2000FBF0` | TinyUF2 `0.8.0` (`0x57755A57`), magic `0xF01669EF` @ `0x2000FFFC`, `_estack <= 0x2000FFF0` |
| **USB Identity** | `0x1915:0x520B` (`MTKB60BLE`) | `0x45D4:0x0111` (`DK6064`) |
| **Matrix rows `r0..r4`** | `PA1, PA2, PA3, PA4, PA5` | `PA1, PA2, PA3, PA5, PA4` (`r3`/`r4` swapped) |
| **VBUS detect** | `PC10` (`EXTI10`, muxed with `PA10` RX) | `PC14` (`EXTI14`, dedicated; **never enable LSE**) |
| **LEDs** | `PC11` ESC, `PB8` Caps (active LOW); `LCTRL` on nRF `P0.01` | `PC3` ESC, `PB5` Caps (active LOW); `LCTRL` on `PA15` (`WK_PIN`) |
| **`WK_PIN` wake/sleep** | Level-driven (`BOARD_WK_PULSE = 0`: HIGH awake, LOW sleep) | **Pulse-wake** (`BOARD_WK_PULSE = 1`: short HIGH pulse wakes, UART `FD 12 5A A5 FF` sleeps) |
| **nRF51 UART** | `TX = P0.09`, `RX = P0.11` | `TX = P0.11`, `RX = P0.09` |
| **2.4 GHz build default** | `ENABLE_RF24=0` in `config.mk` | `ENABLE_RF24=1`, `RECEIVER=logitech` in `config.mk` |

### Why DK6064 Uses `WK_PIN` Pulse Mode
On DK6064, the active-HIGH `LCTRL` LED sits directly on the `PA15` (`WK_PIN`) net (`~1.4 mA` draw whenever `PA15` is HIGH). Keeping `PA15` LOW during idle and waking the nRF51 via a short HIGH pulse (then sleeping via UART frame `FD 12 5A A5 FF` with a radio fallback timer) avoids that `1.4 mA` drain.

---

<details>
<summary>LLM Reference — DK6064 Firmware Parameters & Radio Settings</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### Board Parameters (`firmware/dk6064/`)
- **STM32 UF2 / Linker**: family `0x57755A57`, base `0x08010000`, max `64 KB` (Sector 4), `_estack <= 0x2000FFF0`, magic `0xF01669EF` @ `0x2000FFFC`, `--sp-last`.
- **USB**: `0x45D4:0x0111` (single-source `dk6064.vial.json` -> `usb_id.h`), `bcdDevice 0x92xx` (`cfw2`), Vial UID `DCABBAF31D30018F`.
- **Clocks**: `16 MHz` HSE (`PH0/PH1`) -> `48 MHz` PLL VOS3 (USB); `16 MHz` HSI VOS3 (battery). **Never enable LSE** (`PC14 = VBUS`).
- **Interrupts / Wake**: rows `PA1, PA2, PA3, PA5, PA4` (`EXTI1,2,3,5,4`); VBUS `PC14` (`EXTI14`, unshared); `USART1` RX `PA10` (`EXTI10`, unshared); RTC LSI (`EXTI22`); USB wakeup (`EXTI18`).
- **Bootmagic keys**: row `PA1` with `PB4` (`ESC`) or `PB10` (`9`).
- **Space / Unlock coords**: Vial unlock `(0,0) + (2,13)`; Soft-Lock `Space + U` uses `U = (1,7)` and Space at `(4,4)`, `(4,7)`, `(4,8)`.
- **NV Store**: Sector 3 (`0x0800C000..0x0800FFFF`), magic `"DK62"`, format v5 (`12 x 1280 B` wear-levelled slots, `CRC->DR` + `__REV`); legacy `"DK64"` slots are not migrated.
- **Custom keycodes (`USER00..18`, append-only, identical to MTKB60BLE)**: `00..02` `BT_CH1..3`, `03` `RF_24G`, `04` `BT_UNPAIR`, `05` `RSVD_05` (no-op), `06` `SOFT_LOCK`, `07` `BATT_Q`, `08` `MODE_TOG`, `09` `BT_PAIR`, `10..16` `MAC_MCTL..MAC_SHOT`, `17` `HOST_TOG`, `18` `NKRO_TOG`.
- **Scan & Debounce**: `1 kHz` timer-driven scan (~`16,000 / 48,000` cycles per ms at 48 MHz `[VERIFIED]`), symmetric `5 ms` default debounce (`debounce_flags = 0`).

### Radio Configuration (`firmware/dk6064/nrf51/`)
| Setting | Value |
| --- | --- |
| Pins | `PIN_UART_TX = P0.11`, `PIN_UART_RX = P0.09`, `PIN_WK = P0.00` (`NOPULL`), `P0.01` disconnected (`BOARD_NRF_LED = 0`) |
| Wake / Sleep | `BOARD_WK_PULSE = 1` (pulse wake + `FD 12 5A A5 FF` sleep frame; see [wk_pulse.md](./codebase/nrf51/wk_pulse.md)) |
| Fast / Slow advertising | `20 ms` for `30 s` / `152.5 ms` for `150 s` |
| Preferred BLE connection | `7.5..15 ms`, slave latency `20`, supervision timeout `4 s` |
| UART idle before radio sleep | `22` ticks at `1024 Hz` (`~21.5 ms`) |
| No-link sleep timeout | `10 s` bonded, `30 s` unbonded; pairing window `60 s` |
| 2.4 GHz default | `ENABLE_RF24 = 1`, `RECEIVER = logitech` (or `old`, host-tested only) |

- Custom STM32 firmware targets custom nRF51 firmware only (stock nRF51 leaves `P0.00` pull-up enabled `~250 µA`).
- First custom nRF51 flash overlaps stock data pages from `0x3C000`, so BLE hosts must re-pair once.

</details>
