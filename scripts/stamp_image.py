#!/usr/bin/env python3
"""Stamp a Cortex-M application .bin with CRC-32/MPEG-2 + length in reserved vector slots.

Layout (must match firmware/mtkb60ble/src/hal/image_check.h):
  +0x1C  CRC-32/MPEG-2 (poly 0x04C11DB7, init 0xFFFFFFFF, no reflect, no xorout)
         over bytes [0, len) with bytes 0x1C..0x23 treated as 0x00
  +0x20  image length in bytes (padded to a multiple of 4)

Why: PlumBootloader skips UF2 blocks identical to flash and only erases a sector on the
first non-skipped write, so an unchanged block 0 (vector table) would get wiped. A per-build
CRC in block 0 makes block 0 always differ. The firmware re-checks the CRC at boot.

Usage: python3 -I scripts/stamp_image.py <app.bin> [--max-size 0x10000]
The file is rewritten in place. Idempotent.
"""
import argparse
import struct
import sys

CRC_OFF = 0x1C
LEN_OFF = 0x20
MIN_LEN = 0x200


def crc32_mpeg2(data: bytes, crc: int = 0xFFFFFFFF) -> int:
    for b in data:
        crc ^= b << 24
        for _ in range(8):
            crc = ((crc << 1) ^ 0x04C11DB7) if crc & 0x80000000 else (crc << 1)
            crc &= 0xFFFFFFFF
    return crc


def image_crc(img: bytes) -> int:
    return crc32_mpeg2(img[:CRC_OFF] + b"\x00" * 8 + img[CRC_OFF + 8:])


def stamp(img: bytearray, max_size: int) -> tuple[int, int]:
    while len(img) % 4:
        img.append(0xFF)
    n = len(img)
    if n < MIN_LEN or n > max_size:
        raise ValueError(f"image size {n} outside {MIN_LEN}..{max_size}")
    old_crc, old_len = struct.unpack_from("<II", img, CRC_OFF)
    if (old_crc, old_len) != (0, 0) and old_len != n:
        raise ValueError(
            f"reserved vector slots 0x1C/0x20 not empty (0x{old_crc:08X}/0x{old_len:08X}); refusing to overwrite"
        )
    struct.pack_into("<II", img, CRC_OFF, 0, n)
    crc = image_crc(bytes(img))
    struct.pack_into("<I", img, CRC_OFF, crc)
    return crc, n


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("bin")
    p.add_argument("--max-size", type=lambda s: int(s, 0), default=0x10000)
    a = p.parse_args()
    with open(a.bin, "rb") as f:
        img = bytearray(f.read())
    try:
        crc, n = stamp(img, a.max_size)
    except ValueError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    with open(a.bin, "wb") as f:
        f.write(img)
    print(f"OK: stamped {a.bin}: len={n} (0x{n:X}), crc32/mpeg2=0x{crc:08X}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
