# LLM Knowledge Index

> **Mandatory**: re-read this file and the relevant topic files at session start and after every context compaction. Keep `llm-docs/` updated with verified facts (tag `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`).

## Project
- Two keyboards, documented **independently**: `STM32F401RBT6` (matrix, USB HID, keymap, power) ↔ UART + wake pin ↔ `nRF51822` (BLE/2.4G, stock fw).
- **DK6064**: custom firmware **1.0.3_cfw** in `firmware/dk6064/` (built & host-tested; **0.4.0_cfw** running on hardware).
- **MTKB60BLE**: custom firmware **1.0.3_cfw** in `firmware/mtkb60ble/` (built & host-tested; **0.9.0_cfw** running on hardware; [open items](./mtkb60ble/firmware.md)).
- Versions: `MAJOR.MINOR.PATCH_cfw`, per board; `docs/<board>/changelog.md` is the record; root `README.md` "Current versions" table must match. Both baselines (`dk6064-0.4.0_cfw`, `mtkb60ble-0.9.0_cfw`) build byte-identical from the initial commit of `main` (history squashed 2026-11-28; not tagged yet).
- New board = same 4-directory pattern.
- Agent setup: `AGENTS.md` (rules), `CLAUDE.md` + `.claude/settings.json` (post-compact hook), `GEMINI.md`.

## Topic files
| File | Contents |
| --- | --- |
| [platform.md](./platform.md) | **Shared**: silicon facts, UART frames, board differences, shared code, low-power levers, host notes |
| [vial.md](./vial.md) | **Shared**: Vial protocol 5/6 keycodes, vial-gui startup, macOS HID usages |
| [dk6064/hardware.md](./dk6064/hardware.md) | Chips, clocks, pinout, memory map, guardrails |
| [dk6064/protocols.md](./dk6064/protocols.md) | USB identity, Vial definition, vendor `0xFD` HID, UART frames |
| [dk6064/firmware.md](./dk6064/firmware.md) | Build/test, modules, power, Soft-Lock, keycodes, keymap, NV v3, version/verification log |
| [dk6064/power.md](./dk6064/power.md) | Stock power bugs, 1000 mAh estimate model, optimisation backlog P1–P8 |
| [mtkb60ble/hardware.md](./mtkb60ble/hardware.md) | Pinout, PlumBootloader, USB/Vial/UART protocols, stock behaviour |
| [mtkb60ble/firmware.md](./mtkb60ble/firmware.md) | Build/test, modules, `0xFD` commands, keymap, open items, results, design decisions |
| [mtkb60ble/power.md](./mtkb60ble/power.md) | 1800 mAh estimate, per-state assumptions, voltage-test method |

## Directory rules
| Path | Rule |
| --- | --- |
| `docs/` | Human docs (English): `docs/platform.md` + `README.md` shared; `docs/<board>/` board-only |
| `llm-docs/` | This knowledge base: shared files at root; `<board>/` board-only. Board folders must not depend on each other — put comparisons/shared facts at root |
| `firmware/` | `third_party/` (shared CMSIS + TinyUSB), `dk6064/` and `mtkb60ble/` (each `src/ tests/ vial/ ld/ Makefile`) |
| `scripts/` | shared `bin2uf2.py`, `gen_vial_def.py`; `stamp_image.py` (MTKB60BLE); `dk6064/dk6064_cli.py`, `mtkb60ble/mtkb60ble_cli.py` + `mtkb60ble_backup.py` |
| `resources/` | **READ-ONLY** |
| `temp/`, `tasks/` | Gitignored scratch / task logs (`tasks/YYYY-MM-DD-<slug>/plan.md`; on macOS never create `PLAN.md` beside `plan.md`) |

## Privacy rule
Public repository. Only the maintainer name/e-mail (in `LICENSE`, `README.md`, commit metadata) is allowed. Never put in tracked files: other personal names/usernames, hostnames, home paths, e-mail, device MAC addresses/serials, dump checksums, unit lot codes, personal measurement logs, tokens/keys. Store them in `temp/private/`.

## Must-know rules
- Never erase/DFU the nRF51822.
- DK6064: never write `0x08000000–0x0800BFFF` (TinyUF2); never enable LSE (`PC14` = VBUS detect).
- MTKB60BLE: never send `0x0E` (`RADIO_DFU`); stack `<= 0x2000FBF0`; restore only with the repacked stock image, never raw `CURRENT.UF2`.
- Vial `customKeycodes` order is a binary contract (append-only); `make test` checks it.
- Battery numbers are estimates until current is measured.
