#!/usr/bin/env python3

import argparse
import pathlib
import struct

CRC_OFFSET = 0x1C
LEN_OFFSET = 0x20
MIN_IMAGE_SIZE = 0x200
MAX_IMAGE_SIZE = 0x10000
MPEG2_POLY = 0x04C11DB7


def crc32_mpeg2_bytes(data: bytes) -> int:
    crc = 0xFFFFFFFF
    for byte in data:
        crc ^= byte << 24
        for _ in range(8):
            if crc & 0x80000000:
                crc = ((crc << 1) ^ MPEG2_POLY) & 0xFFFFFFFF
            else:
                crc = (crc << 1) & 0xFFFFFFFF
    return crc


def crc32_mpeg2_words(buf: bytes, skip_offsets: tuple[int, int] = (CRC_OFFSET, LEN_OFFSET)) -> int:
    if len(buf) % 4 != 0:
        raise ValueError(f"Buffer length {len(buf)} is not 4-byte aligned")
    mutable = bytearray(buf)
    for off in skip_offsets:
        if 0 <= off <= len(mutable) - 4:
            mutable[off : off + 4] = b"\x00\x00\x00\x00"
    return crc32_mpeg2_bytes(bytes(mutable))


def stamp_bytes(raw: bytes, max_size: int = MAX_IMAGE_SIZE) -> bytes:
    if max_size > MAX_IMAGE_SIZE:
        raise ValueError(f"max_size 0x{max_size:X} exceeds Sector 4 limit 0x{MAX_IMAGE_SIZE:X}")
    buf = bytearray(raw)
    rem = len(buf) % 4
    if rem != 0:
        buf.extend(b"\xff" * (4 - rem))
    total_len = len(buf)
    if total_len < MIN_IMAGE_SIZE:
        raise ValueError(f"Image size {total_len} below minimum {MIN_IMAGE_SIZE}")
    if total_len > max_size:
        raise ValueError(f"Image size {total_len} exceeds max {max_size}")
    struct.pack_into("<II", buf, CRC_OFFSET, 0, 0)
    crc = crc32_mpeg2_bytes(bytes(buf))
    struct.pack_into("<II", buf, CRC_OFFSET, crc, total_len)
    return bytes(buf)


def stamp_binary(path: pathlib.Path, max_size: int = MAX_IMAGE_SIZE) -> tuple[int, int]:
    raw = path.read_bytes()
    stamped = stamp_bytes(raw, max_size=max_size)
    path.write_bytes(stamped)
    crc, total_len = struct.unpack_from("<II", stamped, CRC_OFFSET)
    return crc, total_len


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Stamp CRC-32/MPEG-2 and length into STM32 image")
    parser.add_argument("binary", type=pathlib.Path)
    args = parser.parse_args(argv)
    crc, total_len = stamp_binary(args.binary)
    print(f"Stamped {args.binary}: len={total_len} crc32=0x{crc:08X}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
