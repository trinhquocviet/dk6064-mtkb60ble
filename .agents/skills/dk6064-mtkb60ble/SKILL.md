---
name: dk6064-mtkb60ble
description: Repo-specific LLM operating guide and domain skill for DK6064 & MTKB60BLE STM32F401RBT6 + nRF51822 bare-metal keyboard firmware. Load automatically for any firmware, build, script, protocol, hardware, or documentation task in this repository.
---

# DK6064-MTKB60BLE LLM Skill

Single-entry operating guide for LLMs working on **MTKB60BLE** and **DK6064** (`STM32F401RBT6` + `nRF51822-QFAA`).

## 1. Context Load Order
Read collapsed `LLM Reference` blocks (`<details>` at bottom of each page) rather than skimming long prose:
1. Always first: `docs/README.md` (`LLM Reference`) and `AGENTS.md`.
2. Shared architecture / protocols: `docs/platform.md`, `docs/vial.md`, `docs/common/codebase/README.md`.
3. Board-specific work: `docs/<board>/{hardware,firmware,flashing,battery,codebase/README}.md`.
4. Before editing any module: read its page in `docs/common/codebase/` or `docs/<board>/codebase/`.

## 2. Board Comparison Matrix (Never Cross-Flash)

| Parameter | MTKB60BLE (`BOARD_ID = 1`) | DK6064 (`BOARD_ID = 2`) |
| --- | --- | --- |
| Radio module | `"TNT-BT M V2"` (`nRF51822-QFAA`) | Raytac `MDBT40-P` (`nRF51822-QFAA`) |
| Bootloader / UF2 family | Plum UF2 `0.0.1` (`STM32F4Plum`) / `0xABCDF401` | TinyUF2 `0.8.0` (`BLADEFLY`) / `0x57755A57` |
| Bootloader RAM magic | `0xC220B134` @ `0x2000FC00` | `0xF01669EF` @ `0x2000FFFC` |
| Initial SP ceiling | `<= 0x2000FBF0` | `<= 0x2000FFF0` |
| App flash ceiling | `<= 64 KB` (`0x08010000..0x0801FFFF`, Sector 4) | `<= 64 KB` (`0x08010000..0x0801FFFF`, Sector 4) |
| USB VID:PID | `0x1915:0x520B` | `0x45D4:0x0111` |
| Matrix rows `r0..r4` | `PA1, PA2, PA3, PA4, PA5` | `PA1, PA2, PA3, PA5, PA4` (`r3`/`r4` swapped) |
| VBUS detect | `PC10` (`EXTI10`, shared with `PA10` RX) | `PC14` (`EXTI14`, dedicated) |
| Radio UART (`TX` / `RX`) | `P0.09` / `P0.11` | `P0.11` / `P0.09` (**swapped!**) |
| `WK_PIN` mode | Level (`BOARD_WK_PULSE = 0`) | Pulse wake (`BOARD_WK_PULSE = 1`) + `FD 12 5A A5 FF` |
| Radio LED (`P0.01`) | `BOARD_NRF_LED = 1` (`LCTRL`) | `BOARD_NRF_LED = 0` (`P0.01` disconnected; `LCTRL` on `PA15`) |
| NV Sector 3 magic | `"MT60"` v5 (`12 x 1280 B`) | `"DK62"` v5 (`12 x 1280 B`) |

## 3. Build Options & Commands

### Shared STM32 Configurator Option (`firmware/common/stm32/config.mk`)
Exactly **one** of `ENABLE_VIAL` or `ENABLE_VIA` must be `1` (the other `0`). Setting both `1`, both `0`, empty, or multi-word values fails the build. Default: `ENABLE_VIAL=1`, `ENABLE_VIA=0`.
- **Vial build (default -> `build/<board>.uf2`)**: `VIA_PROTOCOL_VERSION = 0x0009`, full `0xFE` Vial v6 + XZ `vial_def_xz` + QMK Settings + Dynamic Entries.
- **VIA build (`ENABLE_VIAL=0 ENABLE_VIA=1` -> `build/<board>-via.uf2`)**: `VIA_PROTOCOL_VERSION = 0x000D` (VIA 13), VIA matrix offset (`tx[3..]`), strips `vial_def_xz` and disables Vial-only dynamic engines (`combo`, `tapdance`, `override`, `alt_repeat`) & Vial-only QSIDs (`01/02/07/08/22`; keeps `MT`/`LT`, macros, `QK_REPEAT`, `NKRO_TOG`, and preserves NV intact unless factory-reset), rejects `0xFE 0x00..0x04 / 0x09..0x0D` with `0xFF`, keeps `0xFE 0x05..0x08` unlock for `kbdctl.py` + adds local 2 s USB `ESC+Enter` hold unlock (`vial_hid_poll_local_unlock`). Both `.uf2` outputs coexist without `clean`.

### Build & Test Commands
```bash
make -C firmware/common/stm32 clean all test
make -C firmware/common/nrf51 clean all test
make -C firmware/common/rf24 clean all test

make -C firmware/mtkb60ble/stm32 clean all test
make -C firmware/mtkb60ble/stm32 all test ENABLE_VIAL=0 ENABLE_VIA=1
make -C firmware/mtkb60ble/nrf51 clean all test ENABLE_RF24=1 RF24_UNIFYING_PROTOCOL_CONFIRMED=1

make -C firmware/dk6064/stm32 clean all test
make -C firmware/dk6064/stm32 all test ENABLE_VIAL=0 ENABLE_VIA=1
make -C firmware/dk6064/nrf51 clean all test
```

Host CLI: `python3 scripts/kbdctl.py {list|info|version|status|battery|fault|mode|set-power|ble-name|radio-info|radio-flash|unlock|led-test|boot|reboot|flash}`.

## 4. Non-Negotiable Hardware & Flash Safety Rails
1. **3.6 V max** on both chips; never connect `5 V` (`VIN`) or probe `3V3` while USB-C or battery is attached.
2. **Never UART-DFU nRF51 (`0x0E`, `0x7E05` banned)**; USB radio updates use only the 4 KB loader at `0x1B000` (`FD 14` + unlock + USB power).
3. **Never mass-erase nRF51 (`ERASEALL`)** or write `0x00000..0x1AFFF` (MBR + `S130 v2.0.1`) or UICR. SWD writes `0x1B000..0x3BFFF` only with a verified local 256 KB backup.
4. **Never cross-flash radio images** between MTKB60BLE and DK6064 (UART TX/RX swapped).
5. **Never enable LSE** (`PC14` is `c1` on MTKB60BLE and VBUS on DK6064); always use LSI.
6. **Never regress STM32 RDP 1 -> 0** or write `0x08000000..0x0800BFFF` (bootloader).
7. **Post-SWD POR**: detach SWD and disconnect battery for `>= 5 s` before sleep/power tests (`~4–5 mA` Debug Interface Mode leak).
8. **OpenOCD nRF51 clock**: place `-c "adapter speed 250"` **after** `-f target/nrf51.cfg` (`>= 125 kHz` DIF floor).

## 5. Code, Docs & Repo Governance
Follow `AGENTS.md` for full governance rules. Quick CI-enforced checklist:
- **Zero comments** in `firmware/<board>/**`, `firmware/common/**`, `scripts/**`, Makefiles, `config.mk`, and linker scripts; document every public symbol in `docs/**/codebase/` (`python3 scripts/check_docs_sync.py`).
- **2-part docs**: concise Human guide (top) + collapsed `<details><summary>LLM Reference — ...</summary>` (bottom) with `[VERIFIED]` / `[UNVERIFIED]` / `Unknown` / `Inference` tags.
- **Append-only `customKeycodes`** (`USER05`/`0x7E05` = `RSVD_05` no-op); **no privacy leaks or per-unit tracking**; **never flash, commit, push, or tag** unless the user asks.
