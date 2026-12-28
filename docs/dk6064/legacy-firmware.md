# DK6064 Legacy Custom Firmware (`1.0.3_cfw`)

Historical reference for the original DK6064 custom firmware (`1.0.3_cfw`), superseded by the shared `2.x` architecture (`firmware/dk6064/` + `firmware/common/`) and archived in git `main` at commit `b66f16e`.

- **Current firmware**: see [firmware.md](./firmware.md) and [flashing.md](./flashing.md).
- **Stock rollback image**: `legacy/dk6064/stm32/cbh401_6064_6064.uf2` (180 blocks, TinyUF2 family `0x57755A57`, `0x08010000..0x0801B400`).

---

<details>
<summary>LLM Reference — Archived DK6064 1.0.3_cfw Architecture (commit b66f16e)</summary>

### Build & Layout (at `b66f16e`)
- `make -C firmware/dk6064 clean all test` -> `build/dk6064.uf2` (`SP = 0x2000FFF0`, `Reset = 0x08010401`, Vial UID `dcabbaf31d30018f`, `bcdDevice 0x9103`).
- Modules: `main.c` (1 kHz scan + `__WFI`, Shared HID `EP2` + 8-slot Raw HID TX ring), `matrix.c` (`COL2ROW`, `30 µs` settle, `20 µs` recovery, `5 ms` debounce), `clock.c` (`48 MHz` HSE+PLL VOS2 USB / `16 MHz` HSI VOS3 BLE), `rtc_lpm.c` (LSI RTC, `LPDS|FPDS|LPLVDS` STOP), `flash_store.c` (Sector 3 `"DK64"` v3 `772 B` slots), `keymap.c` (16 `USER` keys), `power_save.c` (5 states), `vial_hid.c` (VIA/Vial + `0xFD` `cfw1`).

### Legacy Power & Soft-Lock
- Defaults: `light_stop_ms = 50`, `deep_sleep_sec = 300`, `ble_wake_ms = 20`, `led_flags = 0x07`.
- Soft-Lock: `WK` LOW, `U` col driven + `U` row `EXTI2` + `PC14` `EXTI14`; `Space + U` (`!H && !J`, `<= 3` keys) 80 ms scan; stuck `U` RTC-only backoff `2/4/8/16/30 s`; USB plug unlocks.

### Legacy Custom Keycodes (`s_user_keys[16]` — dropped in `2.x`!)
- `00..02` `BT_CH1..3` (`07/08/09`), `03` `RF_24G` (`0A`), `04` `MODE_TOG`, `05` `SOFT_LOCK`, `06` `BT_UNPAIR` (`04`), `07` `BT_PAIR` (`0x73` BLE extra), `08` `BATT_Q` (`0x69` BLE extra), `09..15` `MAC_MCTL/LPAD/SPOT/DICT/DND/LOCK/SHOT`.
- **Incompatibility warning**: `2.x` uses the shared MTKB60BLE `USER00..18` ordering (`0x7E05` = no-op) and `"DK62"` NV magic; old `1.0.3_cfw` `.vil` files with custom keycodes must not be imported into `2.x`.

</details>
