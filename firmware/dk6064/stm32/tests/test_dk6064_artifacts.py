import json
import lzma
import pathlib
import struct
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "scripts"))

import bin2uf2
import gen_vial_def
import stamp_image
from kbd import boards


def test_dk6064_vial_json_options_and_xz() -> None:
    vial_path = ROOT / "firmware" / "dk6064" / "stm32" / "vial" / "dk6064.vial.json"
    data = json.loads(vial_path.read_text(encoding="utf-8"))
    gen_vial_def.validate_vial_json(data, "dk6064")
    assert data["vendorId"].lower() == "0x45d4"
    assert data["productId"].lower() == "0x0111"
    labels = [opt if isinstance(opt, str) else opt[0] for opt in data["layouts"]["labels"]]
    assert labels == [
        "Split Backspace",
        "ISO Enter",
        "Row 4 (Left & Right Shift)",
        "Row 5 (Space & Bottom Row)",
    ]
    xz_bytes = gen_vial_def.compress_vial_json(data)
    assert json.loads(lzma.decompress(xz_bytes).decode("utf-8")) == data


def test_dk6064_bin2uf2_target_and_sp_bounds() -> None:
    buf = bytearray(0x200)
    struct.pack_into("<II", buf, 0, 0x2000FFF0, 0x08010201)
    stamped = stamp_image.stamp_bytes(bytes(buf))
    assert len(stamped) == 0x200
    uf2 = bin2uf2.pack_uf2(stamped, target=bin2uf2.DK6064_TARGET, sp_last=True)
    assert len(uf2) == 2 * 512
    addrs = []
    block_nos = []
    for idx in range(2):
        addr, _, block_no, num_blocks, fam = struct.unpack_from("<IIIII", uf2, idx * 512 + 12)
        assert num_blocks == 2
        assert fam == 0x57755A57
        addrs.append(addr)
        block_nos.append(block_no)
    assert addrs == [0x08010100, 0x08010000]
    assert block_nos == [1, 0]

    bad = bytearray(0x200)
    struct.pack_into("<II", bad, 0, 0x2000FFF4, 0x08010201)
    with pytest.raises(ValueError):
        bin2uf2.pack_uf2(bytes(bad), target=bin2uf2.DK6064_TARGET, sp_last=True)


def test_dk6064_board_table_entry() -> None:
    board = boards.BOARDS["dk6064"]
    assert board.bootloader.name == "TinyUF2"
    assert board.bootloader.family_id == 0x57755A57
    assert (0x45D4, 0x0111) in board.vid_pids
    assert boards.match_board({
        "usage_page": boards.RAW_HID_USAGE_PAGE,
        "usage": boards.RAW_HID_USAGE,
        "vendor_id": 0x45D4,
        "product_id": 0x0111,
        "product_string": "DK6064",
    }) == board
