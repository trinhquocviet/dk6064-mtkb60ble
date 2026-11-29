# Project Agent Instructions

This repository builds and flashes firmware for two keyboards: **DK6064** and **MTKB60BLE**.

## Mandatory Rules

1. **Task Tracking (`tasks/`)**
   - For **every** execution/request, create a dedicated directory under `tasks/`:
     `tasks/YYYY-MM-DD-<short-slug>/`
   - Inside that directory, create `plan.md` with the goal, ordered checklist, current progress, decisions, and verification results.
   - Update `plan.md` as steps complete.

2. **Knowledge Base (`llm-docs/`) — LLM-Optimized**
   - Store all technical knowledge, architecture, build/flash procedures, hardware specs, pinouts, toolchains, and lessons learned in `llm-docs/`.
   - Optimize `llm-docs/` for LLM consumption: concise, structured Markdown, clear headings, exact commands/paths, tables, no fluff.
   - Keep `llm-docs/` continuously updated whenever important new information is discovered or changed.
   - Maintain `llm-docs/index.md` as the entry point.

3. **Human Documentation (`docs/`)**
   - Write user-facing and developer-facing documentation in **English** inside `docs/`.
   - Keep `docs/` well-structured and readable for humans (guides, setup, flashing instructions, hardware overview).

4. **Auto Re-Read After Compact**
   - At session start and **immediately after every context compaction**, re-read `llm-docs/index.md` and any relevant files in `llm-docs/` before continuing work.

5. **Documentation Layout**
   - `docs/<board>/` and `llm-docs/<board>/` are independent. Shared or comparative content goes in the parent folder (`docs/platform.md`, `llm-docs/platform.md`, `llm-docs/vial.md`).

6. **Privacy** (public repository)
   - The only personal data allowed in tracked files is the maintainer's name and e-mail in `LICENSE`, `README.md` and commit metadata.
   - Never commit other personal data, hostnames, usernames, home paths, e-mail addresses, device MAC addresses/serials, dump checksums, tokens or keys. Keep values needed for verification in `temp/private/`.

7. **Protected & Ignored Directories**
   - **`resources/` is strictly READ-ONLY**: NEVER create, edit, move, or delete any file inside `resources/`.
   - **`temp/` and `tasks/` are ignored**: Do not commit or treat `temp/` or `tasks/` as project source code. Put scratch/temporary artifacts in `temp/` when needed.
