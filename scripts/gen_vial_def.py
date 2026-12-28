#!/usr/bin/env python3

import argparse
import json
import lzma
import pathlib
from typing import Any

DEFAULT_BOARD = "mtkb60ble"
REQUIRED_CUSTOM_PREFIX = [
    "BT_CH1",
    "BT_CH2",
    "BT_CH3",
    "RF_24G",
    "BT_UNPAIR",
    "RSVD_05",
    "SOFT_LOCK",
    "BATT_Q",
]
UID_BY_BOARD = {
    "mtkb60ble": "4C423036424B544D",
    "dk6064": "DCABBAF31D30018F",
}
FORBIDDEN_KEYCODE_NAMES = {"RADIO_DFU"}
REQUIRED_UNLOCK_COORDS = {(0, 0), (2, 13)}


def parse_kle_positions(keymap: list[Any]) -> list[tuple[int, int, dict[int, int]]]:
    positions: list[tuple[int, int, dict[int, int]]] = []
    for row_idx, row in enumerate(keymap):
        if not isinstance(row, list):
            continue
        for item in row:
            if not isinstance(item, str):
                continue
            parts = item.split("\n")
            coord_str = parts[0].strip()
            if "," not in coord_str:
                raise ValueError(f"Malformed KLE item {item!r} at row {row_idx}: missing row,col")
            r_str, c_str = coord_str.split(",", 1)
            try:
                r_idx = int(r_str.strip())
                c_idx = int(c_str.strip())
            except ValueError as exc:
                raise ValueError(
                    f"Malformed KLE coordinate {coord_str!r} in item {item!r}"
                ) from exc
            opts: dict[int, int] = {}
            if len(parts) > 3 and parts[3].strip():
                opt_str = parts[3].strip()
                if "," not in opt_str:
                    raise ValueError(f"Malformed KLE layout option {opt_str!r} in {item!r}")
                o_str, v_str = opt_str.split(",", 1)
                try:
                    opt_i = int(o_str.strip())
                    opt_val = int(v_str.strip())
                except ValueError as exc:
                    raise ValueError(
                        f"Malformed KLE layout option integers {opt_str!r} in {item!r}"
                    ) from exc
                opts[opt_i] = opt_val
            positions.append((r_idx, c_idx, opts))
    return positions


def parse_usb_id(data: dict[str, Any]) -> tuple[int, int]:
    ids: list[int] = []
    for key in ("vendorId", "productId"):
        raw = data.get(key)
        try:
            val = int(raw, 16)
        except (TypeError, ValueError) as exc:
            raise ValueError(f"{key} must be a hex string like '0x1209', got {raw!r}") from exc
        if not 0x0001 <= val <= 0xFFFF:
            raise ValueError(f"{key} {raw!r} outside 0x0001..0xFFFF")
        ids.append(val)
    return ids[0], ids[1]


def emit_usb_id_header(vid: int, pid: int) -> str:
    return "\n".join(
        [
            "#ifndef PROTOCOL_USB_ID_H",
            "#define PROTOCOL_USB_ID_H",
            "",
            f"#define USB_VID_RELEASE 0x{vid:04X}U",
            f"#define USB_PID_RELEASE 0x{pid:04X}U",
            "",
            "#endif",
            "",
        ]
    )


def validate_vial_json(data: dict[str, Any], board: str = DEFAULT_BOARD) -> None:
    parse_usb_id(data)
    if data.get("lighting") != "none":
        raise ValueError(f"Expected lighting == 'none', got {data.get('lighting')!r}")
    matrix = data.get("matrix", {})
    rows = int(matrix.get("rows", 0))
    cols = int(matrix.get("cols", 0))
    if (rows, cols) != (5, 15):
        raise ValueError(f"Expected 5x15 matrix, got {rows}x{cols}")

    custom_codes = data.get("customKeycodes", [])
    names = [str(entry.get("name", "")) for entry in custom_codes]
    if names[: len(REQUIRED_CUSTOM_PREFIX)] != REQUIRED_CUSTOM_PREFIX:
        raise ValueError(f"customKeycodes append-only prefix mismatch: {REQUIRED_CUSTOM_PREFIX}")
    for name in names:
        if name in FORBIDDEN_KEYCODE_NAMES or "DFU" in name.upper():
            raise ValueError(f"Forbidden radio DFU keycode found: {name}")

    layouts = data.get("layouts", {})
    labels = layouts.get("labels", [])
    keymap = layouts.get("keymap", [])
    parsed = parse_kle_positions(keymap)
    if not parsed:
        raise ValueError("KLE keymap contains no valid matrix coordinates")

    option_choices: list[list[int]] = []
    for label in labels:
        if isinstance(label, list):
            if len(label) < 2:
                raise ValueError(f"Malformed select label {label!r}: needs name and >= 1 choice")
            option_choices.append(list(range(len(label) - 1)))
        else:
            option_choices.append([0, 1])

    for r_idx, c_idx, opts in parsed:
        if not (0 <= r_idx < rows and 0 <= c_idx < cols):
            raise ValueError(f"Coordinate ({r_idx},{c_idx}) outside {rows}x{cols} matrix")
        for opt_i, opt_val in opts.items():
            if not (0 <= opt_i < len(option_choices)):
                raise ValueError(
                    f"KLE option index {opt_i} out of bounds for {len(option_choices)} labels"
                )
            if opt_val not in option_choices[opt_i]:
                raise ValueError(
                    f"KLE option choice {opt_val} invalid for option {opt_i} ({option_choices[opt_i]})"
                )

    all_combos: list[tuple[int, ...]] = [()]
    for choices in option_choices:
        all_combos = [prev + (c,) for prev in all_combos for c in choices]

    for combo in all_combos:
        present: set[tuple[int, int]] = set()
        for r_idx, c_idx, opts in parsed:
            if all(combo[opt_i] == val for opt_i, val in opts.items()):
                present.add((r_idx, c_idx))
        missing = REQUIRED_UNLOCK_COORDS - present
        if missing:
            raise ValueError(f"Unlock coords {missing} missing in layout combo {combo}")


def build_via_definition(data: dict[str, Any]) -> dict[str, Any]:
    out = {key: value for key, value in data.items() if key != "lighting"}
    out["keycodes"] = []
    return out


def compress_vial_json(data: dict[str, Any]) -> bytes:
    canonical = json.dumps(data, separators=(",", ":"), sort_keys=False).encode("utf-8")
    return lzma.compress(canonical, format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC32)


def emit_header(xz_bytes: bytes, uid_bytes: bytes) -> str:
    if len(uid_bytes) != 8:
        raise ValueError("Vial UID must be exactly 8 bytes")
    uid_hex = ", ".join(f"0x{b:02X}U" for b in uid_bytes)
    lines: list[str] = [
        "#ifndef PROTOCOL_VIAL_DEF_H",
        "#define PROTOCOL_VIAL_DEF_H",
        "",
        "#include <stdint.h>",
        "",
        f"#define VIAL_DEF_XZ_LEN {len(xz_bytes)}UL",
        f"#define VIAL_UID_BYTES {{ {uid_hex} }}",
        "",
        "static const uint8_t vial_def_xz[VIAL_DEF_XZ_LEN] = {",
    ]
    for offset in range(0, len(xz_bytes), 12):
        chunk = ", ".join(f"0x{b:02X}U" for b in xz_bytes[offset : offset + 12])
        suffix = "," if offset + 12 < len(xz_bytes) else ""
        lines.append(f"    {chunk}{suffix}")
    lines.extend(["};", "", "#endif", ""])
    return "\n".join(lines)


def generate_vial_header(
    json_path: pathlib.Path,
    out_header: pathlib.Path,
    uid_hex: str | None = None,
    usb_id_header: pathlib.Path | None = None,
    board: str = DEFAULT_BOARD,
    via_json: pathlib.Path | None = None,
) -> int:
    data = json.loads(json_path.read_text(encoding="utf-8"))
    validate_vial_json(data, board)
    xz_bytes = compress_vial_json(data)
    uid_bytes = bytes.fromhex(uid_hex or UID_BY_BOARD[board])
    header_text = emit_header(xz_bytes, uid_bytes)
    out_header.parent.mkdir(parents=True, exist_ok=True)
    out_header.write_text(header_text, encoding="utf-8")
    if usb_id_header is not None:
        vid, pid = parse_usb_id(data)
        usb_id_header.parent.mkdir(parents=True, exist_ok=True)
        usb_id_header.write_text(emit_usb_id_header(vid, pid), encoding="utf-8")
    if via_json is not None:
        via_json.parent.mkdir(parents=True, exist_ok=True)
        via_text = json.dumps(build_via_definition(data), ensure_ascii=False, indent=2) + "\n"
        via_json.write_text(via_text, encoding="utf-8")
    return len(xz_bytes)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate, XZ-compress, and emit Vial C header")
    parser.add_argument("input_json", type=pathlib.Path)
    parser.add_argument("output_header", type=pathlib.Path)
    parser.add_argument("--board", choices=sorted(UID_BY_BOARD), default=DEFAULT_BOARD)
    parser.add_argument("--uid", default=None, help="8-byte Vial UID as hex (default per board)")
    parser.add_argument("--usb-id-header", type=pathlib.Path, default=None)
    parser.add_argument("--via-json", type=pathlib.Path, default=None)
    args = parser.parse_args(argv)
    xz_len = generate_vial_header(
        args.input_json,
        args.output_header,
        uid_hex=args.uid,
        usb_id_header=args.usb_id_header,
        board=args.board,
        via_json=args.via_json,
    )
    print(f"Generated {args.output_header}: xz_len={xz_len}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
