#!/usr/bin/env python3

import argparse
import ast
import io
import os
import pathlib
import re
import tokenize

C_DECL_RE = re.compile(
    r"^(?:extern\s+)?(?:const\s+)?(?:[A-Za-z_]\w*\s+)+\*?([A-Za-z_]\w*)\s*\([^;]*\)\s*;$"
)
TYPEDEF_END_RE = re.compile(r"^\}\s*([A-Za-z_]\w*)\s*;$")
SIMPLE_TYPEDEF_RE = re.compile(r"^typedef\s+.*\b([A-Za-z_]\w*)\s*;$")
DEFINE_RE = re.compile(r"^#\s*define\s+([A-Za-z_]\w*)")
EMAIL_RE = re.compile(r"[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}")
HOME_PATH_RE = re.compile(
    r"(/Users/[A-Za-z0-9._-]+|/home/[A-Za-z0-9._-]+|C:\\\\Users\\\\[A-Za-z0-9._-]+)"
)
MAC_RE = re.compile(r"\b(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}\b")
VENDOR_DIRS = {"third_party"}
GENERATED_HEADERS = {"vial_def.h", "usb_id.h"}
PRIVACY_ROOTS = (
    "README.md",
    "AGENTS.md",
    "CLAUDE.md",
    "GEMINI.md",
    "THIRD_PARTY_NOTICES.md",
    "docs",
    "scripts",
    ".github",
    ".agents/START_HERE.md",
    ".agents/ARCHITECTURE.md",
    ".agents/CONCEPTS.md",
    ".agents/RESOURCES.md",
    ".agents/agents",
    ".agents/rules",
    ".agents/skills/dk6064-mtkb60ble",
    ".agents/skills/mtkb60ble-firmware",
)
SKIP_DIRS = {".git", ".ruff_cache", ".pytest_cache", "__pycache__", "node_modules", ".venv"}
C_KEYWORDS = {
    "auto", "break", "case", "char", "const", "continue", "default", "do", "double", "else",
    "enum", "extern", "float", "for", "goto", "if", "inline", "int", "long", "register",
    "restrict", "return", "short", "signed", "sizeof", "static", "struct", "switch",
    "typedef", "union", "unsigned", "void", "volatile", "while", "bool", "true", "false",
    "uint8_t", "uint16_t", "uint32_t", "uint64_t", "int8_t", "int16_t", "int32_t", "size_t",
    "def", "class", "import", "from", "as", "pass", "raise", "try", "except", "with", "in",
    "not", "and", "or", "is", "None", "True", "False", "function", "export", "let", "var",
}
NORM_TOK_RE = re.compile(r"0x[0-9A-Fa-f]+|\d+|[A-Za-z_]\w*|==|!=|<=|>=|&&|\|\||->|<<|>>|\S")
INT_LIT_RE = re.compile(r"\b(?:0x[0-9A-Fa-f]+|\d+)\b")
HEADER_GUARDS = {
    "BOARD_MTKB60BLE_H",
    "TUSB_CONFIG_H",
    "HAL_IMAGE_CHECK_H",
    "HAL_FAULT_GUARD_H",
    "HAL_BOOTLOADER_H",
    "HAL_CLOCK_H",
    "HAL_GPIO_H",
    "HAL_RTC_LPM_H",
    "HAL_ADC_BATT_H",
    "HAL_UART_BLE_H",
    "HAL_FLASH_STORE_H",
    "KEYBOARD_MATRIX_H",
    "KEYBOARD_KEYMAP_H",
    "KEYBOARD_LED_H",
    "KEYBOARD_POWER_SAVE_H",
    "PROTOCOL_USB_DESCRIPTORS_H",
    "PROTOCOL_VIAL_HID_H",
    "PROTOCOL_VIAL_DEF_H",
    "PROTOCOL_USB_ID_H",
    "PROTOCOL_BLE_BRIDGE_H",
}


def strip_c_string_literals(line: str) -> str:
    out: list[str] = []
    in_str = False
    in_char = False
    escaped = False
    for ch in line:
        if escaped:
            escaped = False
            continue
        if ch == "\\":
            escaped = True
            continue
        if ch == '"' and not in_char:
            in_str = not in_str
            continue
        if ch == "'" and not in_str:
            in_char = not in_char
            continue
        if not in_str and not in_char:
            out.append(ch)
    return "".join(out)


def check_c_like_comments(path: pathlib.Path) -> list[str]:
    errors: list[str] = []
    in_block = False
    for idx, line in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
        code = strip_c_string_literals(line)
        if in_block:
            errors.append(f"{path}:{idx}: inline block comment forbidden")
            if "*/" in code:
                in_block = False
            continue
        if "//" in code:
            errors.append(f"{path}:{idx}: inline '//' comment forbidden")
        if "/*" in code or "*/" in code:
            errors.append(f"{path}:{idx}: inline '/* */' comment forbidden")
            if "/*" in code and "*/" not in code.split("/*", 1)[1]:
                in_block = True
    return errors


def check_python_comments(path: pathlib.Path) -> list[str]:
    errors: list[str] = []
    source = path.read_text(encoding="utf-8")
    try:
        tokens = tokenize.generate_tokens(io.StringIO(source).readline)
        for tok_type, tok_str, start, _, _ in tokens:
            if tok_type == tokenize.COMMENT:
                if start[0] == 1 and tok_str.startswith("#!"):
                    continue
                errors.append(f"{path}:{start[0]}: Python '#' comment forbidden")
    except tokenize.TokenError as exc:
        errors.append(f"{path}: tokenize error {exc}")
    return errors


def check_hash_comments(path: pathlib.Path) -> list[str]:
    errors: list[str] = []
    for idx, line in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
        if "#" in line:
            errors.append(f"{path}:{idx}: '#' comment forbidden")
    return errors


def board_dirs(repo_root: pathlib.Path) -> list[pathlib.Path]:
    fw_root = repo_root / "firmware"
    if not fw_root.is_dir():
        return []
    return sorted(p for p in fw_root.iterdir() if p.is_dir() and p.name not in VENDOR_DIRS)


def unit_dirs(repo_root: pathlib.Path) -> list[pathlib.Path]:
    return [u for b in board_dirs(repo_root) for u in sorted(b.iterdir()) if u.is_dir() and u.name not in SKIP_DIRS]


def build_dirs(repo_root: pathlib.Path) -> set[pathlib.Path]:
    dirs = {(b / "build").resolve() for b in board_dirs(repo_root)}
    dirs.update((u / "build").resolve() for u in unit_dirs(repo_root))
    return dirs


def script_files(repo_root: pathlib.Path) -> list[pathlib.Path]:
    scripts_dir = repo_root / "scripts"
    if not scripts_dir.is_dir():
        return []
    return sorted(p for p in scripts_dir.rglob("*.py") if not SKIP_DIRS.intersection(p.parts))


def read_corpus(paths: list[pathlib.Path]) -> str:
    return "\n".join(p.read_text(encoding="utf-8") for p in paths if p.is_file())


def check_zero_comments(repo_root: pathlib.Path) -> list[str]:
    errors: list[str] = []
    skip_builds = build_dirs(repo_root)
    for board in board_dirs(repo_root):
        for dirpath, dirnames, filenames in os.walk(board):
            cur = pathlib.Path(dirpath).resolve()
            dirnames[:] = sorted(
                d for d in dirnames if d not in SKIP_DIRS and (cur / d).resolve() not in skip_builds
            )
            for fname in sorted(filenames):
                path = cur / fname
                if path.suffix in {".c", ".h", ".ld", ".S", ".s"}:
                    errors.extend(check_c_like_comments(path))
                elif path.suffix == ".py":
                    errors.extend(check_python_comments(path))
                elif path.suffix == ".mk" or path.name == "Makefile":
                    errors.extend(check_hash_comments(path))
    for path in script_files(repo_root):
        errors.extend(check_python_comments(path))
    return errors


def extract_c_symbols(header_path: pathlib.Path) -> list[str]:
    symbols: list[str] = []
    buf: list[str] = []
    brace_depth = 0
    for raw in header_path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line:
            continue
        m_def = DEFINE_RE.match(line)
        if m_def:
            macro = m_def.group(1)
            if macro not in HEADER_GUARDS and not macro.endswith("_H"):
                symbols.append(macro)
            continue
        if line.startswith("#"):
            continue
        if "{" in line and "}" not in line:
            brace_depth += line.count("{") - line.count("}")
            continue
        if brace_depth > 0:
            brace_depth += line.count("{") - line.count("}")
            if brace_depth == 0:
                m_td = TYPEDEF_END_RE.match(line)
                if m_td:
                    symbols.append(m_td.group(1))
            continue
        buf.append(line)
        if not line.endswith(";"):
            continue
        stmt = " ".join(buf)
        buf.clear()
        m_fn = C_DECL_RE.match(stmt)
        if m_fn:
            symbols.append(m_fn.group(1))
            continue
        m_std = SIMPLE_TYPEDEF_RE.match(stmt)
        if m_std and not stmt.startswith("typedef enum"):
            symbols.append(m_std.group(1))
    return symbols


def extract_py_symbols(script_path: pathlib.Path) -> list[str]:
    tree = ast.parse(script_path.read_text(encoding="utf-8"))
    names: list[str] = []
    for node in tree.body:
        if isinstance(node, (ast.FunctionDef, ast.ClassDef)) and not node.name.startswith("_"):
            names.append(node.name)
    return names


def check_docs_sync(repo_root: pathlib.Path) -> list[str]:
    errors: list[str] = []
    all_docs = sorted((repo_root / "docs").rglob("codebase/**/*.md")) if (repo_root / "docs").is_dir() else []
    all_maps = sorted((repo_root / "docs").rglob("codebase/README.md")) if (repo_root / "docs").is_dir() else []
    global_corpus = read_corpus(all_docs)
    global_map = read_corpus(all_maps)

    for board in board_dirs(repo_root):
        board_docs = repo_root / "docs" / board.name / "codebase"
        board_map = board_docs / "README.md"
        shared_docs = repo_root / "docs" / "codebase"
        board_pages = sorted(board_docs.rglob("*.md")) if board_docs.is_dir() else []
        shared_pages = sorted(shared_docs.glob("*.md")) if shared_docs.is_dir() else []
        corpus = read_corpus(board_pages + shared_pages)
        map_text = read_corpus([board_map])
        map_rel = board_map.relative_to(repo_root).as_posix()
        docs_rel = board_docs.relative_to(repo_root).as_posix()
        for unit in unit_dirs(repo_root):
            if unit.parent != board:
                continue
            src_dir = unit / "src"
            if not src_dir.is_dir():
                continue
            for hdr in sorted(src_dir.rglob("*.h")):
                rel_hdr = hdr.relative_to(src_dir).as_posix()
                mapped = (
                    bool(re.search(rf"\b{re.escape(hdr.name)}\b", map_text))
                    or rel_hdr in map_text
                    or f"{hdr.stem}.c/.h" in map_text
                )
                if not mapped:
                    errors.append(f"Header {hdr.relative_to(repo_root)} missing from {map_rel}")
                for sym in extract_c_symbols(hdr):
                    if not re.search(rf"\b{re.escape(sym)}\b", corpus):
                        errors.append(
                            f"C symbol `{sym}` from {hdr.relative_to(repo_root)} missing from {docs_rel}/"
                        )

    for script in script_files(repo_root):
        rel = script.relative_to(repo_root).as_posix()
        if not re.search(rf"\b{re.escape(script.name)}\b", global_map):
            errors.append(f"Script {rel} missing from docs codebase maps")
        for sym in extract_py_symbols(script):
            if not re.search(rf"\b{re.escape(sym)}\b", global_corpus):
                errors.append(f"Python symbol `{sym}` from {rel} missing from docs codebase pages")
    return errors


def parse_canonical_numbers_table(readme: pathlib.Path) -> dict[str, str]:
    if not readme.exists():
        return {}
    table: dict[str, str] = {}
    in_table = False
    for line in readme.read_text(encoding="utf-8").splitlines():
        if line.strip().startswith("## Canonical Numbers Table"):
            in_table = True
            continue
        if in_table:
            if line.startswith("## ") and not line.startswith("## Canonical"):
                break
            if line.startswith("|") and not line.startswith("| Metric") and not line.startswith("| ---"):
                cols = [c.strip().strip("`") for c in line.strip().strip("|").split("|")]
                if len(cols) >= 2:
                    table[cols[0]] = cols[1]
    return table


def check_canonical_and_privacy(repo_root: pathlib.Path) -> list[str]:
    errors: list[str] = []
    for board in board_dirs(repo_root):
        readme = repo_root / "docs" / board.name / "plans" / "README.md"
        if (repo_root / "docs" / board.name / "plans").is_dir() and not parse_canonical_numbers_table(readme):
            errors.append(f"{readme.relative_to(repo_root).as_posix()} missing Canonical Numbers Table")

    stale_doc_checks = [
        (re.compile(r"<\s*2\.1\s*s"), "USB replug latency must match canonical <= 2.2 s"),
        (re.compile(r"\b4-tier\b", re.IGNORECASE), "Must use canonical 6-state / 5-tier"),
        (re.compile(r"\b8-layer\b", re.IGNORECASE), "Must use canonical 5 layers (L0..L4)"),
        (re.compile(r"\b16-slot BLE\b", re.IGNORECASE), "Must use canonical 32-event BLE FIFO"),
    ]

    tracked_roots = [repo_root / name for name in PRIVACY_ROOTS] + board_dirs(repo_root)
    tracked_roots += sorted((repo_root / "legacy").rglob("README.md")) if (repo_root / "legacy").is_dir() else []
    skip_builds = build_dirs(repo_root)
    files: list[pathlib.Path] = []
    for target in tracked_roots:
        if target.is_file():
            files.append(target)
        elif target.is_dir():
            for dirpath, dirnames, filenames in os.walk(target):
                cur = pathlib.Path(dirpath).resolve()
                dirnames[:] = sorted(
                    d for d in dirnames if d not in SKIP_DIRS and (cur / d).resolve() not in skip_builds
                )
                for fname in sorted(filenames):
                    files.append(cur / fname)

    for path in files:
        if path.suffix in {".bin", ".uf2", ".elf", ".map", ".o", ".d"}:
            continue
        text = path.read_text(encoding="utf-8", errors="ignore")
        rel = path.relative_to(repo_root).as_posix()
        for idx, line in enumerate(text.splitlines(), start=1):
            if EMAIL_RE.search(line):
                errors.append(f"{rel}:{idx}: email address forbidden by privacy lint")
            if HOME_PATH_RE.search(line):
                errors.append(f"{rel}:{idx}: local home path forbidden by privacy lint")
            if MAC_RE.search(line):
                errors.append(f"{rel}:{idx}: MAC address forbidden by privacy lint")
            if path.suffix == ".md":
                if line.lstrip().startswith(">"):
                    continue
                for pat, reason in stale_doc_checks:
                    if pat.search(line):
                        errors.append(f"{rel}:{idx}: {reason}")
            if path.suffix in {".c", ".h"} and "tests/" not in rel:
                if re.search(r"BDCR\s*\|=.*LSEON", line):
                    errors.append(f"{rel}:{idx}: enabling LSEON forbidden (PC14 is c1)")
                if re.search(r"\bRADIO_DFU\b", line):
                    errors.append(f"{rel}:{idx}: RADIO_DFU symbol forbidden in firmware source")
                if re.match(r"firmware/[^/]+/nrf51/src/", rel):
                    if re.search(r"SYSTEMOFF\s*=|0x40000500", line):
                        errors.append(f"{rel}:{idx}: direct POWER->SYSTEMOFF write forbidden (use sd_power_system_off)")
                    if re.search(r"\bDISABLEINDEBUG\b", line):
                        errors.append(f"{rel}:{idx}: MPU->DISABLEINDEBUG write forbidden")
                    if re.search(r"\bNRF_CLOCK_LF_SRC_XTAL\b", line):
                        errors.append(f"{rel}:{idx}: NRF_CLOCK_LF_SRC_XTAL forbidden (use RC)")
    return errors


def _normalize_line_tokens(line: str) -> str:
    tokens = NORM_TOK_RE.findall(line)
    norm: list[str] = []
    for tok in tokens:
        if tok in C_KEYWORDS:
            norm.append(tok)
        elif re.fullmatch(r"0x[0-9A-Fa-f]+|\d+", tok):
            norm.append("_N")
        elif re.fullmatch(r"[A-Za-z_]\w*", tok):
            norm.append("_I")
        else:
            norm.append(tok)
    return " ".join(norm)


def _extract_numeric_runs(text: str, run_len: int = 12) -> set[tuple[str, ...]]:
    runs: set[tuple[str, ...]] = set()
    for block in re.findall(r"[\{\[]([^\{\}\[\]]{40,})[\}\]]", text):
        nums = INT_LIT_RE.findall(block)
        for i in range(max(0, len(nums) - run_len + 1)):
            chunk = tuple(n.lower() for n in nums[i : i + run_len])
            if len(set(chunk)) >= 6:
                runs.add(chunk)
    return runs


def run_similarity_scan(repo_root: pathlib.Path, window: int = 5) -> tuple[list[str], str]:
    ref_root = repo_root / "temp" / "ref-repo"
    if not ref_root.exists():
        return (["temp/ref-repo missing (fail-closed similarity check)"], "Similarity scan: ERROR missing temp/ref-repo")

    sim_skip = SKIP_DIRS | {"third_party", "build", "dist", "target"}
    ref_files: list[pathlib.Path] = []
    for dirpath, dirnames, filenames in os.walk(ref_root):
        dirnames[:] = sorted(d for d in dirnames if d not in sim_skip)
        for fname in sorted(filenames):
            p = pathlib.Path(dirpath) / fname
            if p.suffix in {".c", ".h", ".py", ".ts"}:
                ref_files.append(p)

    if not ref_files:
        return (["temp/ref-repo contains 0 reference files"], "Similarity scan: ERROR 0 ref files")

    ref_exact: dict[tuple[str, ...], str] = {}
    ref_norm: dict[tuple[str, ...], str] = {}
    ref_nums: dict[tuple[str, ...], str] = {}
    for rf in ref_files:
        rel_rf = rf.relative_to(repo_root).as_posix()
        txt = rf.read_text(encoding="utf-8", errors="ignore")
        lines = [
            ln.strip()
            for ln in txt.splitlines()
            if len(ln.strip()) >= 16
            and not ln.strip().startswith(("#include", "#define", "#endif", "#ifndef", "#ifdef", "//", "*", "/*"))
        ]
        for i in range(max(0, len(lines) - window + 1)):
            ref_exact.setdefault(tuple(lines[i : i + window]), rel_rf)
        norm_lines = [_normalize_line_tokens(ln) for ln in lines if len(_normalize_line_tokens(ln)) >= 14]
        for i in range(max(0, len(norm_lines) - (window + 2) + 1)):
            ngram = tuple(norm_lines[i : i + window + 2])
            if len(set(ngram)) >= 3:
                ref_norm.setdefault(ngram, rel_rf)
        for num_run in _extract_numeric_runs(txt):
            ref_nums.setdefault(num_run, rel_rf)

    hits: list[str] = []
    own_files = sorted(
        [
            p
            for unit in unit_dirs(repo_root)
            if (unit / "src").is_dir()
            for p in (unit / "src").rglob("*.[ch]")
            if p.name not in GENERATED_HEADERS
        ]
        + script_files(repo_root)
    )
    for own in own_files:
        rel_own = own.relative_to(repo_root).as_posix()
        txt = own.read_text(encoding="utf-8", errors="ignore")
        lines = [
            (idx + 1, ln.strip())
            for idx, ln in enumerate(txt.splitlines())
            if len(ln.strip()) >= 16
            and not ln.strip().startswith(("#include", "#define", "#endif", "#ifndef", "#ifdef"))
        ]
        for i in range(max(0, len(lines) - window + 1)):
            gram = tuple(item[1] for item in lines[i : i + window])
            if gram in ref_exact:
                hits.append(f"EXACT: {rel_own}:{lines[i][0]} == {ref_exact[gram]} | {gram[0]}")
        norm_items = [
            (ln_no, _normalize_line_tokens(raw))
            for ln_no, raw in lines
            if len(_normalize_line_tokens(raw)) >= 14
        ]
        for i in range(max(0, len(norm_items) - (window + 2) + 1)):
            ngram = tuple(item[1] for item in norm_items[i : i + window + 2])
            if ngram in ref_norm:
                hits.append(f"NORM: {rel_own}:{norm_items[i][0]} ~= {ref_norm[ngram]} | {ngram[0]}")
        for num_run in _extract_numeric_runs(txt):
            if num_run in ref_nums:
                hits.append(f"TABLE: {rel_own} numeric run == {ref_nums[num_run]} | {num_run[:4]}")

    summary = (
        f"Similarity scan: {len(ref_files)} ref files, {len(own_files)} project files, "
        f"{len(hits)} hits"
    )
    return hits, summary


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Enforce zero-comment, docs sync, canonical & privacy rules")
    parser.add_argument("--root", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parent.parent)
    parser.add_argument("--similarity", action="store_true")
    args = parser.parse_args(argv)

    repo_root = args.root.resolve()
    errors: list[str] = []
    errors.extend(check_zero_comments(repo_root))
    errors.extend(check_docs_sync(repo_root))
    errors.extend(check_canonical_and_privacy(repo_root))

    if args.similarity:
        hits, summary = run_similarity_scan(repo_root)
        print(summary)
        for h in hits[:20]:
            print(f"  {h}")
        if hits:
            errors.append(f"Similarity scan failed ({len(hits)} hits)")

    if errors:
        for err in errors:
            print(f"ERROR: {err}")
        return 1

    print("check_docs_sync: PASS (zero-comment, docs-sync, canonical, privacy clean)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
