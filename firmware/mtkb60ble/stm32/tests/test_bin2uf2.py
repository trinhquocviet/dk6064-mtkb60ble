import pathlib
import struct
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "scripts"))

import bin2uf2


def _sample_bin(size: int = 1024, sp: int = 0x2000FBF0, reset: int = 0x08010201) -> bytes:
    buf = bytearray(i & 0xFF for i in range(size))
    struct.pack_into("<II", buf, 0, sp, reset)
    return bytes(buf)


def test_pack_uf2_sp_last_and_sp_first_orders() -> None:
    raw = _sample_bin(800)
    uf2_last = bin2uf2.pack_uf2(raw, sp_last=True)
    assert len(uf2_last) == 4 * 512
    blocks = [uf2_last[i : i + 512] for i in range(0, len(uf2_last), 512)]
    block_nos = [struct.unpack_from("<I", blk, 20)[0] for blk in blocks]
    assert block_nos == [1, 2, 3, 0]

    for blk in blocks:
        m0, m1, flags, target, pay_len, bno, nblocks, fam = struct.unpack_from("<8I", blk, 0)
        end_magic = struct.unpack_from("<I", blk, 508)[0]
        assert m0 == bin2uf2.UF2_MAGIC_START0
        assert m1 == bin2uf2.UF2_MAGIC_START1
        assert flags == bin2uf2.UF2_FLAG_FAMILY
        assert pay_len == 256
        assert nblocks == 4
        assert fam == 0xABCDF401
        assert target == 0x08010000 + bno * 256
        assert end_magic == bin2uf2.UF2_MAGIC_END

    tail_blk = blocks[2]
    assert tail_blk[32 : 32 + 32] == raw[3 * 256 : 800]
    assert tail_blk[32 + 32 : 32 + 256] == b"\xff" * (256 - 32)
    assert blocks[3][32 : 32 + 256] == raw[0:256]

    uf2_first = bin2uf2.pack_uf2(raw, sp_last=False)
    blocks_first = [uf2_first[i : i + 512] for i in range(0, len(uf2_first), 512)]
    assert [struct.unpack_from("<I", blk, 20)[0] for blk in blocks_first] == [0, 1, 2, 3]


def test_pack_uf2_rejects_bad_sp_reset_size_or_ceiling_override() -> None:
    assert len(bin2uf2.pack_uf2(_sample_bin(1024, sp=0x2000FBF0))) == 4 * 512
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(_sample_bin(1024, sp=0x2000FBF4))
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(_sample_bin(1024, sp=0x2000FB01))
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(_sample_bin(1024, sp=0x1FFFFFFC))
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(_sample_bin(1024, sp=0x2000FC00))
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(_sample_bin(1024, reset=0x08008001))
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(_sample_bin(1024, reset=0x08010200))
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(_sample_bin(0x10004))
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(_sample_bin(1024), max_size=0x20000)
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(_sample_bin(1024, sp=0x2000FFF0), sp_max=0x20010000)
