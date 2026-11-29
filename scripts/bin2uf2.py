#!/usr/bin/env python3
"""Convert STM32F401RB application binary into UF2 image and validate safety invariants."""

import argparse
import struct
from pathlib import Path

UF2_MAGIC_START0 = 0x0A324655
UF2_MAGIC_START1 = 0x9E5D5157
UF2_MAGIC_END = 0x0AB16F30
UF2_FLAG_FAMILY_ID = 0x00002000

DEFAULT_FAMILY_ID = 0x57755A57  # DK6064 TinyUF2 STM32F4 family ID
DEFAULT_APP_BASE = 0x08010000
DEFAULT_MAX_SIZE = 0x10000      # 64 KB Sector 4
FLASH_END = 0x08040000          # 256 KB upper flash ceiling (Sectors 0-5)
SP_MIN = 0x20000400
DEFAULT_SP_MAX = 0x2000FFF0     # Preserve 0x2000FFFC TinyUF2 jump magic
PAYLOAD_SIZE = 256


def convert_and_verify(
    bin_path: Path,
    uf2_path: Path,
    family_id: int = DEFAULT_FAMILY_ID,
    app_base: int = DEFAULT_APP_BASE,
    max_size: int = DEFAULT_MAX_SIZE,
    sp_max: int = DEFAULT_SP_MAX,
) -> None:
    if app_base < DEFAULT_APP_BASE:
        raise ValueError(f"Unsafe app_base 0x{app_base:08X} < 0x{DEFAULT_APP_BASE:08X} (protects bootloader/NV)")
    if max_size <= 0 or app_base + max_size > FLASH_END:
        raise ValueError(f"Slot 0x{app_base:08X}+0x{max_size:X} exceeds flash ceiling 0x{FLASH_END:08X}")
    if sp_max < SP_MIN:
        raise ValueError(f"Invalid sp_max 0x{sp_max:08X} < 0x{SP_MIN:08X}")

    data = bin_path.read_bytes()
    if len(data) < 8:
        raise ValueError(f"Binary too small: {len(data)} bytes")
    if len(data) > max_size:
        raise ValueError(f"Binary exceeds 0x{max_size:X} byte limit: {len(data)} bytes")

    sp, reset = struct.unpack_from("<II", data, 0)
    if not (SP_MIN <= sp <= sp_max):
        raise ValueError(f"Initial SP 0x{sp:08X} outside safe range [0x{SP_MIN:08X}..0x{sp_max:08X}]")
    if (reset & 1) == 0 or not (app_base <= reset < app_base + max_size):
        raise ValueError(f"Reset vector 0x{reset:08X} is not a valid Thumb address in app slot")

    # Pad to 256-byte UF2 blocks
    padded = data + b"\xFF" * ((PAYLOAD_SIZE - (len(data) % PAYLOAD_SIZE)) % PAYLOAD_SIZE)
    num_blocks = len(padded) // PAYLOAD_SIZE

    out = bytearray()
    for idx in range(num_blocks):
        target = app_base + idx * PAYLOAD_SIZE
        if target < app_base or target >= app_base + max_size:
            raise ValueError(f"Unsafe UF2 block target 0x{target:08X} touches bootloader/EEPROM")
        payload = padded[idx * PAYLOAD_SIZE : (idx + 1) * PAYLOAD_SIZE]
        hdr = struct.pack(
            "<8I",
            UF2_MAGIC_START0,
            UF2_MAGIC_START1,
            UF2_FLAG_FAMILY_ID,
            target,
            PAYLOAD_SIZE,
            idx,
            num_blocks,
            family_id,
        )
        block = hdr + payload + b"\x00" * (512 - 32 - PAYLOAD_SIZE - 4) + struct.pack("<I", UF2_MAGIC_END)
        assert len(block) == 512
        out.extend(block)

    uf2_path.write_bytes(bytes(out))
    print(
        f"OK: {bin_path.name} ({len(data)} B) -> {uf2_path.name} "
        f"({num_blocks} blocks, family=0x{family_id:08X}, base=0x{app_base:08X}, "
        f"SP=0x{sp:08X}, Reset=0x{reset:08X})"
    )


def parse_args() -> argparse.Namespace:
    int_auto = lambda s: int(s, 0)
    p = argparse.ArgumentParser(description="Convert STM32F401 binary to validated UF2 image")
    p.add_argument("bin_path", type=Path, help="Input raw .bin")
    p.add_argument("uf2_path", type=Path, help="Output .uf2")
    p.add_argument("--family", type=int_auto, default=DEFAULT_FAMILY_ID, help="UF2 family ID (default: 0x57755A57)")
    p.add_argument("--base", type=int_auto, default=DEFAULT_APP_BASE, help="Flash app base (default: 0x08010000)")
    p.add_argument("--max-size", type=int_auto, default=DEFAULT_MAX_SIZE, help="Max app size (default: 0x10000)")
    p.add_argument("--sp-max", type=int_auto, default=DEFAULT_SP_MAX, help="Max safe initial SP (default: 0x2000FFF0)")
    return p.parse_args()


def main() -> int:
    args = parse_args()
    convert_and_verify(
        args.bin_path,
        args.uf2_path,
        family_id=args.family,
        app_base=args.base,
        max_size=args.max_size,
        sp_max=args.sp_max,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
