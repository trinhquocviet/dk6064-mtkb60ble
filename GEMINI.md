# GEMINI.md

Read and follow [AGENTS.md](./AGENTS.md) for all project rules.

## Quick Checklist for Gemini
- On session start: read `.agents/skills/dk6064-mtkb60ble/SKILL.md`, `docs/README.md` (`LLM Reference`), the relevant `docs/<board>/*.md`, and `tasks/audit/{progress.md,issues.md}`.
- Active work: packets marked `READY_FOR_AUDIT` or `READY_FOR_REAUDIT` in `tasks/audit/progress.md`; each names its handoff file under `tasks/`.
- Audit and build roles follow `.agents/rules/builder-audit-workflow.md` and `.agents/agents/audit-agent.md`; never mix both roles in one step.
- Zero comments in `firmware/` and `scripts/`; document in `docs/<board>/codebase/` and `docs/<board>/codebase/README.md`.
- Never flash, commit, push or tag unless the owner asks.
