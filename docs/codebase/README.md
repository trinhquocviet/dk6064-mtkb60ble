# Shared Codebase Documentation (`docs/codebase/`)

Project source files carry **zero inline comments**. Module documentation, symbol contracts, and register notes live here and in each board's `docs/<board>/codebase/`.

| Scope | Code | Documentation Index |
| --- | --- | --- |
| Shared host tools | `scripts/*.py` | [scripts.md](./scripts.md) · [kbdctl.md](./kbdctl.md) |
| Shared firmware | `firmware/common/{stm32,nrf51,rf24}/` | [docs/common/codebase/README.md](../common/codebase/README.md) |
| MTKB60BLE | `firmware/mtkb60ble/{stm32,nrf51}/` | [docs/mtkb60ble/codebase/README.md](../mtkb60ble/codebase/README.md) |
| DK6064 | `firmware/dk6064/{stm32,nrf51}/` | [docs/dk6064/codebase/README.md](../dk6064/codebase/README.md) |

---

<details>
<summary>LLM Reference — Automated Documentation & Safety Enforcement</summary>

`scripts/check_docs_sync.py` (invoked by every `make test`) auto-discovers `firmware/<board>/<unit>/` (excluding `third_party`) and enforces:
1. **Zero comments**: no `//`, `/* */`, or `#` comments in `.c/.h/.ld/.S/.s/.py/.mk/Makefile` (exemptions: `#!` shebang on line 1, `#ifndef` include guards, `firmware/third_party/`).
2. **Symbol sync**: every header in `<unit>/src/` is listed in `docs/<board>/codebase/README.md`, every public C macro/typedef/function appears in `docs/<board>/codebase/` or `docs/codebase/`, and every script + public Python `def`/`class` in `scripts/` appears in codebase docs.
3. **Canonical & safety lint**: rejects stale architecture terms, `BDCR |= LSEON`, `RADIO_DFU`, direct `POWER->SYSTEMOFF` / `0x40000500`, `DISABLEINDEBUG`, and `NRF_CLOCK_LF_SRC_XTAL`.
4. **Privacy lint**: blocks e-mail addresses, local home paths (`/Users/`, `/home/`, `C:\Users\`), and MAC addresses across tracked docs, scripts, and firmware.
5. **Similarity scan (`--similarity`)**: optional fail-closed n-gram/token/table check against local reference repository when present.

</details>
