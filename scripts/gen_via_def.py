#!/usr/bin/env python3
"""Generate a VIA V2 or V3 definition JSON from a Vial definition JSON."""
from __future__ import annotations

import argparse
import json
from pathlib import Path

V2_FIELDS = (
    "name",
    "vendorId",
    "productId",
    "lighting",
    "matrix",
    "layouts",
    "customKeycodes",
    "menus",
    "keycodes",
)
V3_FIELDS = tuple(k for k in V2_FIELDS if k != "lighting")


def build_via_definition(vial_data: dict, fmt: str) -> dict:
    if fmt not in ("v2", "v3"):
        raise ValueError(f"Unsupported VIA format: {fmt}")
    allowed = V2_FIELDS if fmt == "v2" else V3_FIELDS
    out = {k: vial_data[k] for k in allowed if k in vial_data}
    if fmt == "v3" and "keycodes" not in out and vial_data.get("lighting") == "none":
        # Avoid @the-via/reader defaulting to ["qmk_lighting"] when no lighting subsystem exists
        out["keycodes"] = []
    return out


def main() -> int:
    p = argparse.ArgumentParser(description="Generate VIA V2/V3 JSON from Vial JSON")
    p.add_argument("vial_json", type=Path, help="Input Vial JSON path")
    p.add_argument("out_json", type=Path, help="Output VIA JSON path")
    p.add_argument("--format", choices=("v2", "v3"), required=True, help="Target VIA definition format")
    args = p.parse_args()

    vial_data = json.loads(args.vial_json.read_text(encoding="utf-8"))
    out_data = build_via_definition(vial_data, args.format)
    args.out_json.parent.mkdir(parents=True, exist_ok=True)
    args.out_json.write_text(
        json.dumps(out_data, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
