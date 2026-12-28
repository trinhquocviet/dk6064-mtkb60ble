@AGENTS.md

## Quick checklist for Claude
- Session start or after `/compact`: read `.agents/skills/dk6064-mtkb60ble/SKILL.md`, `docs/README.md` (`LLM Reference`), the relevant `docs/**` files, and `tasks/audit/{progress.md,issues.md}`. Session hooks in `.claude/settings.json` print a reminder summary.
- Before `/compact`: flush facts to `docs/` (`LLM Reference`), update the active `tasks/<slug>/plan.md` and `tasks/audit/`.
- No comments in `firmware/<board>/**` or `scripts/**`; document in `docs/<board>/codebase/` and `docs/<board>/codebase/README.md`.
- Shared rules, roles and skills live in `.agents/`; `.claude/agents` and `.claude/skills` are symlinks.
