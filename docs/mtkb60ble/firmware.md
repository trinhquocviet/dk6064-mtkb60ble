# MTKB60BLE Firmware Architecture

Bare-metal C11 firmware built on CMSIS and TinyUSB (`<= 64 KB` Flash in Sector 4), sharing core STM32, nRF51, and 2.4 GHz modules with DK6064 under `firmware/common/`.

## Module Layers

```mermaid
flowchart TD
  Main["main.c (boot + 1 kHz superloop)"] --> App["app/* (g_app context & orchestration)"]
  App --> Kbd["keyboard/* (matrix, keymap_*, led, power_save)"]
  App --> Proto["protocol/* (usb_descriptors, vial_hid, ble_bridge, radio_link)"]
  Kbd --> HAL["hal/* (clock, gpio, rtc_lpm, adc_batt, flash_store, uart_ble, fault_guard, image_check, bootloader)"]
  Proto --> HAL
  HAL --> TP["third_party/{cmsis,tinyusb}"]
  Proto -.->|USART1 0xFD..0xFF| NRF["common/nrf51 + mtkb60ble/nrf51 + common/rf24"]
```

- **Shared STM32 core (`firmware/common/stm32/src/`)**: `main.c`, `app/*`, `hal/*` (except `bootloader.c`), `keyboard/*` (except `keymap_default.h`), `protocol/*`, `startup_stm32f401rb.c`, `board_common.h`, `tusb_config.h`.
- **Board-specific STM32 files (`firmware/mtkb60ble/stm32/`)**: `src/board.h`, `src/hal/bootloader.c`, `src/keyboard/keymap_default.h`, `ld/stm32f401rb_plum_uf2.ld`, `vial/mtkb60ble.vial.json`, generated `vial_def.h` & `usb_id.h`.
- **Radio (`firmware/common/nrf51/`, `firmware/mtkb60ble/nrf51/`, `firmware/common/rf24/`)**: custom `S130 v2.0.1` BLE HID + optional Logitech-Unifying-compatible 2.4 GHz link + 4 KB USB update loader.

## Performance & Power Design

- **1 kHz Deterministic Scan**: `COL2ROW` scan (`< 300 µs` pass) followed by `__WFI()` until the next 1 ms tick or EXTI event.
- **Per-Key Debounce**: symmetric `5 ms` default (rejects short electrical noise on ungrounded plates); optional eager press (`debounce_flags = 1`).
- **1000 Hz USB & Suspend**: TinyUSB Shared HID (`6KRO`/`NKRO` + Consumer + System) backed by an 8-slot Shared HID FIFO and 4-slot Raw HID FIFO, plus `USB_SUSPENDED` (`<= 300 µA` on 3.3 V rail with D+ pull-up connected) and remote wake.
- **Non-Blocking LEDs**: ESC (`PC11`) and Caps (`PB8`) blink patterns run from `uptime_ms` state machines with zero busy-wait delays.

## Reliability & Recovery Guards

- **Hardware CRC-32 Boot & NV Check**: `stamp_image.py` embeds canonical CRC-32/MPEG-2 and image length at offsets `0x1C` / `0x20`. The STM32 hardware `CRC` peripheral verifies the image at boot and every `1280 B` NV v5 slot in `~1 ms`.
- **3-Fault Guard (`BKP1R..BKP4R`)**: 3 consecutive faults within 10 s of boot trigger Plum UF2 recovery (`0x2000FC00 = 0xC220B134`).
- **Lazy Sector 3 NV**: reading settings never erases Sector 3; stock EEPROM stays intact until the first settings save.

## Zero-Comment Standard

Project source files in `firmware/` and `scripts/` contain zero inline comments (`scripts/check_docs_sync.py` enforced by `make test`). Full per-module symbol and register docs live in [`docs/mtkb60ble/codebase/`](./codebase/README.md) and [`docs/common/codebase/`](../common/codebase/README.md).

---

<details>
<summary>LLM Reference — MTKB60BLE Firmware Invariants & Budgets</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### Build & Image Limits (`[VERIFIED]`)
- **STM32 Flash ceiling**: `<= 65,536 B` (`0x10000`, Sector 4 at `0x08010000`). CRC-32/MPEG-2 (`poly 0x04C11DB7`, init `0xFFFFFFFF`, no reflect/xorout, STM32 `CRC->DR` fed with `__REV(word)`) stored at `0x1C`, length at `0x20`.
- **Stack ceiling**: `_estack <= 0x2000FBF0` (preserves Plum RAM magic at `0x2000FC00`).
- **NV Store**: Sector 3 (`0x0800C000..0x0800FFFF`, 16 KB), magic `"MT60"`, format v5, `12 x 1280 B` wear-levelled slots, idle-gated writes (`>= 300 ms` matrix idle + empty ready TX queues, `3 s` ceiling, `5 s` retry backoff, power-safe VBUS/ADC check before erase).
- **LTO link order**: explicit ordered object list in `Makefile` (LTO binary layout depends on link order).

### Runtime Budgets & Queues
- **Matrix**: `5x15` `COL2ROW`, `1 kHz` loop, symmetric `5 ms` default debounce (`debounce_flags = 0`, eager optional via `1`).
- **USB HID**: `1000 Hz` (`bInterval = 1`), 8-slot ordered Shared HID FIFO (Report `1` 6KRO, `2` 21-byte NKRO, `3` System, `4` Consumer) + 4-slot Raw HID TX FIFO (`0xFF60/0x61`, 32 B).
- **BLE Bridge**: `USART1` `115200 8N1`, 64 B TX/RX rings, 32-event BLE FIFO (`128 B`) during `BLE_RECONNECTING` (`1200 ms` reconnect timeout, `3 s` all-keys-up ceiling, `12 ms` pacing).
- **Power FSM**: 6-state / 5-tier (`USB_ACTIVE`, `USB_SUSPENDED`, `BLE_ACTIVE`, `BLE_LIGHT_STOP`, `BLE_DEEP_SLEEP`, `SOFT_LOCK`); `DBGMCU->CR` cleared at cold boot in release builds so SWD cannot latch STOP clocks.
- **Fault guard**: `BKP1R..BKP4R`; `fault_guard_mark_healthy()` called at `uptime_ms >= 10000`.
- **Keymap**: 5 layers (`L0..L4`), 8 macros (`256 B`), 8 Tap Dance, 8 Combos, 4 Key Overrides, 4 Alt Repeat, QSIDs `{1, 2, 7, 8, 21, 22}`.

### Host Testing
- `make -C firmware/mtkb60ble/stm32 clean all test` runs ASan/UBSan C tests, Python artifact/Vial/CLI tests, `elf-check`, and `scripts/check_docs_sync.py`.
- `make -C firmware/common/stm32 clean all test` cross-compiles all shared objects across level and pulse board configs and runs shared ASan/UBSan suites.

</details>
