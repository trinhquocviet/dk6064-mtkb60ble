# CLAUDE.md

Read and follow [AGENTS.md](./AGENTS.md) for all project rules.

## Quick Checklist for Claude
- **On session start or after `/compact`**: Immediately read `llm-docs/index.md` (and relevant `llm-docs/*.md` files). The `SessionStart` (`compact`) hook in `.claude/settings.json` will also remind you and print `llm-docs/index.md`.
- **Every execution**: Create `tasks/YYYY-MM-DD-<slug>/plan.md` and track progress there.
- **Knowledge updates**: Update `llm-docs/` whenever you learn new facts about DK6064 or MTKB60BLE build/flash workflows.
- **Human docs**: Write English documentation in `docs/`.
- **Boundaries**: Never modify `resources/`. Keep scratch files in `temp/`. Both `temp/` and `tasks/` are gitignored.
