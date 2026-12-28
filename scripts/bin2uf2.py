#!/usr/bin/env python3

import argparse
import pathlib
import struct
from dataclasses import dataclass

UF2_MAGIC_START0 = 0x0A324655
UF2_MAGIC_START1 = 0x9E5D5157
UF2_MAGIC_END = 0x0AB16F30
UF2_FLAG_FAMILY = 0x00002000

DEFAULT_BASE_ADDR = 0x08010000
DEFAULT_MAX_SIZE = 0x10000
DEFAULT_SP_MIN = 0x20000000
PAYLOAD_SIZE = 256


@dataclass(frozen=True)
class Target:
    name: str
    family_id: int
    sp_max: int


MTKB60BLE_TARGET = Target("mtkb60ble", 0xABCDF401, 0x2000FBF0)
DK6064_TARGET = Target("dk6064", 0x57755A57, 0x2000FFF0)
TARGETS = {t.name: t for t in (MTKB60BLE_TARGET, DK6064_TARGET)}


def pack_uf2(
    bin_bytes: bytes,
    base: int = DEFAULT_BASE_ADDR,
    target: Target = MTKB60BLE_TARGET,
    max_size: int = DEFAULT_MAX_SIZE,
    sp_max: int | None = None,
    sp_last: bool = True,
) -> bytes:
    limit = target.sp_max if sp_max is None else sp_max
    if max_size > DEFAULT_MAX_SIZE:
        raise ValueError(f"max_size 0x{max_size:X} exceeds Sector 4 limit 0x{DEFAULT_MAX_SIZE:X}")
    if limit < DEFAULT_SP_MIN or limit > target.sp_max:
        raise ValueError(
            f"sp_max 0x{limit:08X} outside {target.name} safe ceiling 0x{target.sp_max:08X}"
        )
    if len(bin_bytes) < 8:
        raise ValueError("Binary too short for Cortex-M vector table")
    if len(bin_bytes) > max_size:
        raise ValueError(f"Binary size {len(bin_bytes)} exceeds limit {max_size}")
    init_sp, reset_vec = struct.unpack_from("<II", bin_bytes, 0)
    if init_sp < DEFAULT_SP_MIN or init_sp > limit or (init_sp & 3) != 0:
        raise ValueError(
            f"Initial SP 0x{init_sp:08X} outside safe range [0x{DEFAULT_SP_MIN:08X}..0x{limit:08X}]"
        )
    if reset_vec < base or reset_vec >= (base + max_size) or (reset_vec & 1) == 0:
        raise ValueError(f"Reset vector 0x{reset_vec:08X} invalid for base 0x{base:08X}")

    chunks = [
        bin_bytes[i : i + PAYLOAD_SIZE]
        for i in range(0, len(bin_bytes), PAYLOAD_SIZE)
    ]
    num_blocks = len(chunks)
    block_order = (
        [*range(1, num_blocks), 0] if (sp_last and num_blocks > 1) else list(range(num_blocks))
    )

    out = bytearray()
    for block_no in block_order:
        chunk = chunks[block_no]
        padded_chunk = chunk.ljust(PAYLOAD_SIZE, b"\xff").ljust(476, b"\x00")
        header = struct.pack(
            "<IIIIIIII",
            UF2_MAGIC_START0,
            UF2_MAGIC_START1,
            UF2_FLAG_FAMILY,
            base + block_no * PAYLOAD_SIZE,
            PAYLOAD_SIZE,
            block_no,
            num_blocks,
            target.family_id,
        )
        block = header + padded_chunk + struct.pack("<I", UF2_MAGIC_END)
        if len(block) != 512:
            raise AssertionError("UF2 block size mismatch")
        out.extend(block)
    return bytes(out)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Convert stamped STM32 binary into UF2")
    parser.add_argument("input_bin", type=pathlib.Path)
    parser.add_argument("output_uf2", type=pathlib.Path)
    parser.add_argument("--board", choices=sorted(TARGETS), default=MTKB60BLE_TARGET.name)
    parser.add_argument("--sp-last", action="store_true")
    args = parser.parse_args(argv)

    raw = args.input_bin.read_bytes()
    uf2_bytes = pack_uf2(raw, target=TARGETS[args.board], sp_last=args.sp_last)
    args.output_uf2.write_bytes(uf2_bytes)
    print(f"Packed {args.output_uf2}: blocks={len(uf2_bytes) // 512} sp_last={args.sp_last}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
