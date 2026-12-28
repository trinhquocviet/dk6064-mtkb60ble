#!/usr/bin/env python3

import argparse
import pathlib
import re
import struct
import zlib
from collections.abc import Iterable
from dataclasses import dataclass

LOADER_BASE = 0x1B000
LOADER_SIZE = 0x1000
APP_BASE = 0x1C000
APP_MAX = 0x1FC00
RECORD_ADDR = 0x3BC00
IMAGE_MAGIC = 0x5544524D
CONFIRM_MAGIC = 0x4B4F4F4B
HEADER_LEN = 20
MIN_APP_LEN = 192
RAM_LOW = 0x20002080
RAM_END = 0x20004000


@dataclass(frozen=True)
class RadioImage:
    board: int
    version: tuple[int, int, int]
    header: bytes
    app: bytes


def check_vectors(data: bytes, base: int, limit: int) -> None:
    if len(data) < MIN_APP_LEN or len(data) > limit:
        raise ValueError(f"Image size {len(data)} is outside {MIN_APP_LEN}..{limit}")
    sp, reset = struct.unpack_from("<II", data, 0)
    if not RAM_LOW < sp <= RAM_END or sp % 8 != 0 or reset % 2 != 1 or not base < reset < base + len(data):
        raise ValueError(f"Bad start of image: sp=0x{sp:08X} reset=0x{reset:08X} for 0x{base:X}")


def build_update(app: bytes, board: int, version: tuple[int, int, int]) -> bytes:
    app = app + b"\xFF" * (-len(app) % 4)
    check_vectors(app, APP_BASE, APP_MAX)
    head = struct.pack("<I4BII", IMAGE_MAGIC, board, *version, len(app), zlib.crc32(app))
    return head + struct.pack("<I", zlib.crc32(head)) + app


def parse_update(data: bytes) -> RadioImage:
    if len(data) < HEADER_LEN:
        raise ValueError("Not a radio update file: too short")
    magic, board, major, minor, patch, length, crc, head_crc = struct.unpack_from("<I4BIII", data, 0)
    if magic != IMAGE_MAGIC or head_crc != zlib.crc32(data[: HEADER_LEN - 4]):
        raise ValueError("Not a radio update file: bad header")
    app = data[HEADER_LEN:]
    if len(app) != length or zlib.crc32(app) != crc:
        raise ValueError("Radio update file is damaged")
    check_vectors(app, APP_BASE, APP_MAX)
    return RadioImage(board, (major, minor, patch), data[:HEADER_LEN], app)


def _record(kind: int, addr: int, payload: bytes) -> str:
    body = bytes((len(payload), (addr >> 8) & 0xFF, addr & 0xFF, kind)) + payload
    return ":" + (body + bytes((-sum(body) & 0xFF,))).hex().upper()


def to_hex(parts: Iterable[tuple[int, bytes]]) -> str:
    lines = []
    for base, data in parts:
        upper = None
        for off in range(0, len(data), 16):
            addr = base + off
            if addr >> 16 != upper:
                upper = addr >> 16
                lines.append(_record(4, 0, struct.pack(">H", upper)))
            lines.append(_record(0, addr & 0xFFFF, data[off : off + 16]))
    return "\n".join([*lines, _record(1, 0, b"")]) + "\n"


def read_board_header(path: pathlib.Path) -> tuple[int, tuple[int, int, int]]:
    text = path.read_text(encoding="utf-8")

    def value(name: str) -> int:
        match = re.search(rf"^#define {name} (\d+)U$", text, re.MULTILINE)
        if match is None:
            raise ValueError(f"{name} not found in {path.name}")
        return int(match.group(1))

    version = tuple(value(f"BOARD_RADIO_VERSION_{part}") for part in ("MAJOR", "MINOR", "PATCH"))
    return value("BOARD_ID"), version


def main() -> int:
    parser = argparse.ArgumentParser(description="Pack the nRF51 loader and radio application")
    parser.add_argument("--loader", type=pathlib.Path, required=True)
    parser.add_argument("--app", type=pathlib.Path, required=True)
    parser.add_argument("--board-header", type=pathlib.Path, required=True)
    parser.add_argument("--update", type=pathlib.Path, required=True, help="Output file for kbdctl radio-flash")
    parser.add_argument("--hex", type=pathlib.Path, required=True, help="Output file for the first SWD flash")
    args = parser.parse_args()
    loader = args.loader.read_bytes()
    check_vectors(loader, LOADER_BASE, LOADER_SIZE)
    board, version = read_board_header(args.board_header)
    update = build_update(args.app.read_bytes(), board, version)
    image = parse_update(update)
    record = image.header + struct.pack("<I", CONFIRM_MAGIC)
    args.update.write_bytes(update)
    args.hex.write_text(to_hex([(LOADER_BASE, loader), (APP_BASE, image.app), (RECORD_ADDR, record)]), encoding="ascii")
    print(
        f"Radio image: PASS (board={board} version={'.'.join(map(str, version))} "
        f"loader={len(loader)}/{LOADER_SIZE} B app={len(image.app)}/{APP_MAX} B)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
