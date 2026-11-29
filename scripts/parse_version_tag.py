#!/usr/bin/env python3
"""Resolve firmware version macros from a Git tag (or exact tag on HEAD).

If HEAD has no matching tag (only a commit hash), prints nothing so Makefile
falls back to the default values defined in src/version.h.

Supported tag formats:
  - Global (both boards): v1.2.3, 1.2.3, 1.2.3_cfw, v1.2.3_cfw
  - Per-board:            dk6064-1.2.3_cfw, dk6064-v1.2.3, mtkb60ble-1.2.3_cfw, ...
"""

import argparse
import re
import subprocess
import sys


def detect_git_tag() -> str:
    try:
        out = subprocess.check_output(
            ["git", "describe", "--tags", "--exact-match", "HEAD"],
            stderr=subprocess.DEVNULL,
            text=True,
        ).strip()
        return out
    except Exception:
        return ""


def parse_tag(tag: str, board: str):
    if not tag:
        return None
    # Board-prefixed tag: e.g. dk6064-v1.0.3, dk6064-1.0.3_cfw
    m_board = re.fullmatch(
        r"([a-z0-9]+)-v?([0-9])\.([0-9])\.([0-9])(?:_cfw)?",
        tag,
        re.IGNORECASE,
    )
    if m_board:
        if board and m_board.group(1).lower() != board.lower():
            return None
        return int(m_board.group(2)), int(m_board.group(3)), int(m_board.group(4))

    # Global tag: e.g. v1.0.3, 1.0.3, 1.0.3_cfw, v1.0.3_cfw
    m_global = re.fullmatch(r"v?([0-9])\.([0-9])\.([0-9])(?:_cfw)?", tag, re.IGNORECASE)
    if m_global:
        return int(m_global.group(1)), int(m_global.group(2)), int(m_global.group(3))

    return None


def main() -> int:
    p = argparse.ArgumentParser(description="Parse firmware version from Git tag")
    p.add_argument("--board", default="", help="Board name (dk6064 or mtkb60ble)")
    p.add_argument("--tag", default="", help="Explicit tag (default: exact tag on HEAD)")
    p.add_argument("--mode", choices=["cflags", "string"], default="cflags")
    args = p.parse_args()

    tag = args.tag.strip() if args.tag else detect_git_tag()
    parsed = parse_tag(tag, args.board)
    if parsed is None:
        return 0

    maj, minor, patch = parsed
    ver_str = f"{maj}.{minor}.{patch}_cfw"
    if args.mode == "string":
        print(ver_str)
    else:
        print(
            f'-DFW_VERSION_MAJOR={maj}U '
            f'-DFW_VERSION_MINOR={minor}U '
            f'-DFW_VERSION_PATCH={patch}U '
            f'-DFW_VERSION_STRING=\\"{ver_str}\\"'
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
