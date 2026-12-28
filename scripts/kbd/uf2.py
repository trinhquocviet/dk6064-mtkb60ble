import errno
import os
import pathlib
import shutil
import struct
import sys
from collections.abc import Callable

from bin2uf2 import UF2_FLAG_FAMILY, UF2_MAGIC_END, UF2_MAGIC_START0, UF2_MAGIC_START1

from kbd.boards import Bootloader

BLOCK_SIZE = 512
MAX_PAYLOAD_SIZE = 476
COPY_RESET_ERRNOS = (errno.EIO, errno.ENXIO, errno.ENOENT, errno.ENODEV)


def uf2_family(data: bytes) -> int:
    if len(data) < BLOCK_SIZE:
        raise ValueError("UF2 file is shorter than one block")
    return struct.unpack_from("<I", data, 28)[0]


def validate(data: bytes, bootloader: Bootloader) -> int:
    if not data or len(data) % BLOCK_SIZE != 0:
        raise ValueError(f"Invalid UF2 size {len(data)} (expected a non-empty multiple of 512)")
    total = len(data) // BLOCK_SIZE
    seen: set[int] = set()
    for i in range(total):
        blk = data[i * BLOCK_SIZE : (i + 1) * BLOCK_SIZE]
        m0, m1, flags, addr, size, bno, tot, fam = struct.unpack_from("<IIIIIIII", blk, 0)
        if m0 != UF2_MAGIC_START0 or m1 != UF2_MAGIC_START1 or struct.unpack_from("<I", blk, 508)[0] != UF2_MAGIC_END:
            raise ValueError(f"Block {i}: invalid UF2 magic")
        if not flags & UF2_FLAG_FAMILY or fam != bootloader.family_id:
            raise ValueError(f"Block {i}: family 0x{fam:08X} is not {bootloader.name} 0x{bootloader.family_id:08X}")
        if size == 0 or size > MAX_PAYLOAD_SIZE:
            raise ValueError(f"Block {i}: payload size {size} out of range 1..{MAX_PAYLOAD_SIZE}")
        if addr < bootloader.app_start or addr + size > bootloader.app_end:
            raise ValueError(
                f"Block {i}: 0x{addr:08X}..0x{addr + size:08X} outside "
                f"0x{bootloader.app_start:08X}..0x{bootloader.app_end:08X}"
            )
        if tot != total or bno >= total or bno in seen:
            raise ValueError(f"Block {i}: sequence {bno}/{tot} mismatch")
        seen.add(bno)
    return total


def default_roots() -> list[pathlib.Path]:
    if sys.platform == "darwin":
        return [pathlib.Path("/Volumes")]
    user = os.environ.get("USER", "")
    return [pathlib.Path("/media") / user, pathlib.Path("/run/media") / user, pathlib.Path("/media")]


def _has_marker(drive: pathlib.Path, marker: str) -> bool:
    try:
        return any(p.name.upper() == marker for p in drive.iterdir())
    except OSError:
        return False


def find_drive(bootloader: Bootloader, roots: list[pathlib.Path] | None = None) -> pathlib.Path | None:
    for root in roots if roots is not None else default_roots():
        if not root.is_dir():
            continue
        for drive in sorted(root.iterdir()):
            if drive.is_dir() and _has_marker(drive, bootloader.marker):
                return drive
    return None


def wait_drive(
    bootloader: Bootloader,
    timeout_s: float,
    sleep: Callable[[float], None],
    present: bool = True,
    finder: Callable[[Bootloader], pathlib.Path | None] = find_drive,
) -> pathlib.Path | None:
    waited = 0.0
    while True:
        drive = finder(bootloader)
        if (drive is not None) == present or waited >= timeout_s:
            return drive
        sleep(0.5)
        waited += 0.5


def backup_drive(drive: pathlib.Path, dest: pathlib.Path) -> list[str]:
    dest.mkdir(parents=True, exist_ok=True)
    copied = []
    for item in sorted(drive.iterdir()):
        if item.is_file() and not item.name.startswith("."):
            shutil.copyfile(item, dest / item.name)
            copied.append(item.name)
    return copied


def copy_image(image: pathlib.Path, drive: pathlib.Path) -> bool:
    try:
        shutil.copyfile(image, drive / image.name)
        os.sync()
    except OSError as exc:
        if exc.errno not in COPY_RESET_ERRNOS:
            raise
        return False
    return True
