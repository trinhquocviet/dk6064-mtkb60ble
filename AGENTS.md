# Project Agent Instructions (single source of truth)

Shared rules for Claude Code, Antigravity / Gemini and Codex in **DK6064-MTKB60BLE**.

## Goal
Custom bare-metal firmware, host tools and documentation for two `STM32F401RBT6` + `nRF51822` keyboards:

| Board | Firmware | Code |
| --- | --- | --- |
| **MTKB60BLE** | Custom firmware for both chips: USB, BLE (3 hosts, custom name), Logitech-Unifying-compatible 2.4 GHz, radio update over USB | `firmware/mtkb60ble/` |
| **DK6064** | Same features as MTKB60BLE, shared code | `firmware/dk6064/` |

Targets: 1000 Hz USB with low-latency `5x15` scan, 6-month battery (`<= 240 uA` average), out-of-the-box Vial/VIA WebHID configurators.

Open work and known problems: `docs/README.md`, section *Open work*. Keep that list current.

## Layout
| Path | Purpose | Git |
| --- | --- | --- |
| `firmware/third_party/` | Vendored CMSIS, TinyUSB, nRF51 S130/nrfx headers (upstream headers kept) | tracked |
| `firmware/<board>/<unit>/` | One build unit per chip: `stm32/`, `nrf51/`. Shared code: `firmware/common/{stm32,nrf51,rf24}/`. Each has `Makefile`, `src/`, `tests/` | tracked |
| `scripts/` | Shared tools (`bin2uf2`, `stamp_image`, `gen_vial_def`, `radio_image`, `check_docs_sync`) and the keyboard CLI `kbdctl.py` + `kbd/` (one board table in `kbd/boards.py`) | tracked |
| `docs/` | Unified documentation (English): concise human overview + collapsed `LLM Reference` block per page. Shared at root (`README.md` index, `platform.md`, `vial.md`, `codebase/`); board docs in `docs/<board>/` (`codebase/` per module, guides, runbooks) | tracked |
| `legacy/` | Stock firmware backups. Only `README.md` files tracked | images ignored |
| `.agents/skills/dk6064-mtkb60ble/` | Repo-specific LLM skill (`SKILL.md`, auto-loaded by compatible LLM tools) | tracked |
| `.agents/` (other) | Local-only rules, roles, and personal skills | ignored |
| `.claude/` | Claude hooks + symlinks into `.agents/` (local only) | ignored |
| `tasks/` | Task plans `tasks/YYYY-MM-DD-<slug>/plan.md`, audit ledger `tasks/audit/` | ignored |
| `temp/` | Scratch, probe tools, `temp/private/`, read-only `temp/ref-repo/` | ignored |
| `resources/` | Read-only reference material (if present) | read-only |

Adding a board: `firmware/<board>/<unit>/`, a `Board` entry in `scripts/kbd/boards.py`, `docs/<board>/`. Board folders never depend on each other. Code shared by two boards moves to `firmware/common/` only when the second board needs it.

## Mandatory rules
1. **Context load / save**
   - At session start and right after every compaction, read `docs/README.md` (`LLM Reference`), the relevant `docs/**` `LLM Reference` sections and `tasks/audit/{progress.md,issues.md}`.
   - Save every verified fact (pinout, power, protocol, decision) to the `LLM Reference` section of the relevant `docs/` file at once, tagged `[VERIFIED]`, `[UNVERIFIED]`, `Unknown` or `Inference`.
   - Before `/compact`, flush state to `docs/`, the active `tasks/<slug>/plan.md` and `tasks/audit/`.
2. **Zero comments in code (CI-enforced)**
   - No `//`, `/* */` or explanatory `#` comments in `firmware/<board>/**`, `scripts/**`, Makefiles or linker scripts. Exceptions: include guards, shebangs, vendor files in `firmware/third_party/`.
   - Document every module, public symbol, state machine and register note in `docs/<board>/codebase/` (shared tools: `docs/codebase/`) and keep `docs/<board>/codebase/README.md` in sync. `scripts/check_docs_sync.py` (run by `make test`) fails otherwise.
3. **Design quality**
   - One module, one responsibility (SOLID): HAL owns registers, keyboard engines own logic, protocol layers own wire formats; dependencies point down (`main` -> protocol/keyboard -> HAL -> CMSIS).
   - Hot paths (scan, debounce, report) stay allocation-free and bounded; measure size and timing before and after a change.
   - Any refactor of audited code must keep `make test` green and, when behaviour must not change, keep the built image byte-identical or explain each difference.
4. **Ponytail + Caveman + RTK**: follow `.agents/rules/ponytail-caveman-rtk.md` (YAGNI ladder before code, terse chat, batched `rtk` CLI). Docs, plans and commits stay in clear technical English.
5. **Task and audit tracking**: one `tasks/YYYY-MM-DD-<slug>/plan.md` per task (never `PLAN.md` beside it on macOS). Follow `.agents/rules/builder-audit-workflow.md`: update `tasks/audit/progress.md`, send the `audit-agent` after local checks, fix `OPEN`/`REOPENED` issues by severity, never self-mark `VERIFIED`.
6. **Hardware and flash safety**
   - **3.6 V max** on both chips. Never connect 5 V `VIN`. Never connect a probe `3V3` while battery or USB-C is attached.
   - **Never DFU an `nRF51822` over UART**: never send `0x0E` or expose `RADIO_DFU` (`0x7E05`). Only exception: our own radio loader (`firmware/common/nrf51/loader/`), entered by frame `0x14` with the Vial unlock and USB power. It never writes `0x00000..0x1BFFF`, the bond pages or UICR. Erase an nRF51 only with a verified full backup in `legacy/` and owner sign-off (`docs/mtkb60ble/nrf51-flash-rollback.md`).
   - Radio updates: `kbdctl.py radio-flash build/nrf51_radio.upd --unlock` once the loader is on the board. SWD only for the first install (`nrf51_full.hex`) and for recovery. Never cross-flash radio images: the UART pins are swapped between the boards.
   - An SWD attach keeps the nRF51 in debug mode until a power cycle: System OFF is only emulated and flash write protection is off. Repeat radio, sleep and battery tests after a power cycle with the probe removed. Do not attach a probe during a battery test.
   - **Never enable LSE** (`PC14` is a matrix column on MTKB60BLE and VBUS detect on DK6064). Use LSI.
   - **Never regress STM32 RDP 1 -> 0** (mass erase, bootloader lost). Never write the bootloader area `0x08000000..0x0800BFFF`.
   - MTKB60BLE Plum bootloader: `SP <= 0x2000FBF0` (keep `0x2000FC00` magic), app `<= 64 KB` in Sector 4, CRC-32/MPEG-2 stamp, UF2 family `0xABCDF401`.
   - DK6064 TinyUF2: family `0x57755A57`, magic `0xF01669EF` at `0x2000FFFC`, `SP <= 0x2000FFF0`.
   - If the STM32 bootloader drive does not mount or plain SWD scan fails (`SWD invalid ACK` / `SWD scan failed`), automatically retry with NRST (`monitor connect_rst enable` + `monitor swd_scan`, then `monitor reset`) before asking the user to replug with `ESC`. Never write `0x08000000..0x0800BFFF`.
7. **Privacy (public repository)**
   - Personal data allowed only as the maintainer name and e-mail in `LICENSE` and commit metadata.
   - Never commit home paths, hostnames, usernames, MAC addresses, serials, dump checksums, personal measurement logs, Wi-Fi credentials, tokens or keys. Keep them in `temp/private/`.
   - Never commit vendor firmware images or nRF51 `FICR`/`UICR` dumps (they live in `legacy/`, ignored).
8. **References**: keep `temp/ref-repo/` read-only. GPL code (`lotlab-*`) is a design reference only: never copy it; `make test` runs a similarity scan when `temp/ref-repo/` exists. Interop constants and design-idea credits go in `THIRD_PARTY_NOTICES.md`.
9. **Vial custom keycodes are append-only** per board (`USER05` / `0x7E05` stays a no-op).
10. **Do not track individual keyboards** (both boards)
   - Docs, rules and memory describe the board type and the source only. Never record which unit has which firmware version, flash dates per unit, or labels such as "keyboard A / B". Read the version from the keyboard when it is needed (`kbdctl.py info`, `radio-info`).
   - The owner names the board type (MTKB60BLE or DK6064); take it as given and do not ask which unit it is. On a flash request: build from the current source, flash both chips, verify by readback.
   - Still allowed: "since `x.y.z`" for features, the changelog, and hardware test results that apply to the board type.
11. Edit shared rules, roles and skills only in `.agents/`.
