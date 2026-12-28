import os
import pathlib
import struct
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "scripts"))

import stamp_image


def test_crc32_mpeg2_known_vectors() -> None:
    assert stamp_image.crc32_mpeg2_bytes(b"12345678") == 0x49E3C2FB
    assert stamp_image.crc32_mpeg2_bytes(b"123456789") == 0x0376E6E7
    words_8 = struct.unpack("<2I", b"12345678")
    assert len(words_8) == 2
    assert stamp_image.crc32_mpeg2_words(b"12345678", skip_offsets=(-1, -1)) == 0x49E3C2FB


def test_stamp_bytes_golden_and_padding() -> None:
    golden_raw = bytes(i & 0xFF for i in range(512))
    golden_stamped = stamp_image.stamp_bytes(golden_raw)
    crc_g, len_g = struct.unpack_from("<II", golden_stamped, stamp_image.CRC_OFFSET)
    assert len_g == 512
    assert crc_g == 0xDD644BB5

    padded_from_511 = stamp_image.stamp_bytes(b"\x55" * 0x1FF)
    assert len(padded_from_511) == 0x200
    assert padded_from_511[0x1FF] == 0xFF

    padded_from_513 = stamp_image.stamp_bytes(bytes(i & 0xFF for i in range(0x201)))
    assert len(padded_from_513) == 0x204
    assert padded_from_513[0x201:0x204] == b"\xff\xff\xff"

    exact_64k = stamp_image.stamp_bytes(b"\xaa" * 0x10000)
    _, len_64k = struct.unpack_from("<II", exact_64k, stamp_image.CRC_OFFSET)
    assert len_64k == 0x10000


def test_stamp_bytes_limits_and_safety_ceiling() -> None:
    with pytest.raises(ValueError):
        stamp_image.stamp_bytes(b"\x00" * 0x100)
    with pytest.raises(ValueError):
        stamp_image.stamp_bytes(b"\x00" * 0x10004)
    with pytest.raises(ValueError):
        stamp_image.stamp_bytes(b"\x00" * 0x10004, max_size=0x20000)


def test_real_built_binary_if_present() -> None:
    env_path = os.environ.get("BUILT_BIN_PATH")
    if env_path:
        bin_path = pathlib.Path(env_path)
        if not bin_path.is_absolute():
            bin_path = ROOT / "firmware" / "mtkb60ble" / "stm32" / bin_path
        assert bin_path.exists(), f"BUILT_BIN_PATH does not exist: {bin_path}"
    else:
        bin_path = ROOT / "firmware" / "mtkb60ble" / "stm32" / "build" / "mtkb60ble.bin"
        if not bin_path.exists():
            pytest.skip("build/mtkb60ble.bin not built")
    data = bin_path.read_bytes()
    assert 0x200 <= len(data) <= 0x10000
    crc, length = struct.unpack_from("<II", data, stamp_image.CRC_OFFSET)
    assert length == len(data)
    assert crc == stamp_image.crc32_mpeg2_words(data)
