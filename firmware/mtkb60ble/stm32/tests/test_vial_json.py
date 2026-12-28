import copy
import itertools
import json
import lzma
import pathlib
import re
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "scripts"))

import gen_vial_def


def _load_vial(board: str = "mtkb60ble") -> dict:
    vial_path = ROOT / "firmware" / board / "stm32" / "vial" / f"{board}.vial.json"
    return json.loads(vial_path.read_text(encoding="utf-8"))


@pytest.mark.parametrize("board", ["mtkb60ble", "dk6064"])
def test_vial_json_valid_and_xz_roundtrip(board: str) -> None:
    data = _load_vial(board)
    gen_vial_def.validate_vial_json(data, board)

    names = [entry["name"] for entry in data["customKeycodes"]]
    assert names[:8] == [
        "BT_CH1",
        "BT_CH2",
        "BT_CH3",
        "RF_24G",
        "BT_UNPAIR",
        "RSVD_05",
        "SOFT_LOCK",
        "BATT_Q",
    ]
    assert "RADIO_DFU" not in names

    xz_bytes = gen_vial_def.compress_vial_json(data)
    assert xz_bytes[:6] == b"\xfd7zXZ\x00"
    decompressed = json.loads(lzma.decompress(xz_bytes).decode("utf-8"))
    assert decompressed == data


@pytest.mark.parametrize("board", ["mtkb60ble", "dk6064"])
def test_every_layout_choice_fills_the_board(board: str) -> None:
    data = _load_vial(board)
    labels = data["layouts"]["labels"]
    counts = [2 if isinstance(label, str) else len(label) - 1 for label in labels]
    for combo in itertools.product(*(range(count) for count in counts)):
        widths = [0.0] * 5
        seen = set()
        for row in data["layouts"]["keymap"]:
            width = 1.0
            for item in row:
                if isinstance(item, dict):
                    width = item.get("w", 1.0)
                    continue
                parts = item.split("\n")
                option = parts[3] if len(parts) > 3 else ""
                if not option or combo[int(option.split(",")[0])] == int(option.split(",")[1]):
                    assert parts[0] not in seen, (combo, parts[0])
                    seen.add(parts[0])
                    widths[int(parts[0].split(",")[0])] += width
                width = 1.0
        expected = [15.0, 13.5, 15.0, 15.0, 15.0] if combo[1] else [15.0] * 5
        assert widths == expected, combo


@pytest.mark.parametrize(
    ("board", "expected"),
    [
        (
            "mtkb60ble",
            {
                "0,0": "0,14",
                "0,1": "0,13 0,14",
                "1,0": "1,13 2,13",
                "1,1": "2,13 2,12",
                "2,0": "3,0 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,13",
                "2,1": "3,0 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,13 3,14",
                "2,2": "3,0 3,1 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,13",
                "2,3": "3,0 3,1 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,13 3,14",
                "2,4": "3,0 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,12 3,13 3,14",
                "2,5": "3,0 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,13 3,14",
                "2,6": "3,0 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,12 3,13",
                "3,0": "4,0 4,1 4,2 4,7 4,9 4,10 4,12 4,14",
                "3,1": "4,0 4,1 4,2 4,7 4,9 4,10 4,11 4,12 4,14",
                "3,2": "4,0 4,1 4,2 4,3 4,7 4,8 4,9 4,10 4,12 4,14",
                "3,3": "4,0 4,1 4,2 4,3 4,7 4,8 4,9 4,10 4,11 4,12 4,14",
                "3,4": "4,0 4,1 4,2 4,7 4,10 4,12 4,14",
                "3,5": "4,0 4,1 4,2 4,3 4,7 4,8 4,9 4,10 4,11 4,12 4,14",
            },
        ),
        (
            "dk6064",
            {
                "0,0": "0,13",
                "0,1": "0,13 0,14",
                "1,0": "1,13 2,13",
                "1,1": "2,13 2,12",
                "2,0": "3,0 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,13",
                "2,1": "3,0 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,13 3,14",
                "2,2": "3,0 3,1 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,13",
                "2,3": "3,0 3,1 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,13 3,14",
                "2,4": "3,0 3,2 3,3 3,4 3,5 3,6 3,7 3,8 3,9 3,10 3,11 3,12 3,13 3,14",
                "3,0": "4,0 4,1 4,2 4,7 4,10 4,11 4,13 4,14",
                "3,1": "4,0 4,1 4,2 4,7 4,10 4,11 4,12 4,13 4,14",
                "3,2": "4,0 4,1 4,2 4,4 4,7 4,8 4,10 4,11 4,13 4,14",
                "3,3": "4,0 4,1 4,2 4,4 4,7 4,8 4,10 4,11 4,12 4,13 4,14",
            },
        ),
    ],
)
def test_layout_choices_use_the_wired_matrix_positions(board: str, expected: dict) -> None:
    got: dict[str, list[str]] = {}
    for row in _load_vial(board)["layouts"]["keymap"]:
        for item in row:
            if isinstance(item, str) and item.count("\n") >= 3:
                parts = item.split("\n")
                got.setdefault(parts[3], []).append(parts[0])
    assert {choice: " ".join(keys) for choice, keys in got.items()} == expected


@pytest.mark.parametrize("board", ["mtkb60ble", "dk6064"])
def test_via_v3_definition_is_current(board: str) -> None:
    via_path = ROOT / "firmware" / board / "stm32" / "via" / f"{board}.via-v3.json"
    via = json.loads(via_path.read_text(encoding="utf-8"))
    assert via == gen_vial_def.build_via_definition(_load_vial(board))
    assert "lighting" not in via and via["keycodes"] == []


def test_emit_header_and_validation_negatives() -> None:
    hdr = gen_vial_def.emit_header(b"\xfd7zXZ\x00\x01\x02", b"\x01\x02\x03\x04\x05\x06\x07\x08")
    assert "#ifndef PROTOCOL_VIAL_DEF_H" in hdr
    assert "#define VIAL_DEF_XZ_LEN 8UL" in hdr
    assert "0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U, 0x08U" in hdr
    with pytest.raises(ValueError):
        gen_vial_def.emit_header(b"\x00", b"\x01\x02")

    base = _load_vial()

    bad_light = copy.deepcopy(base)
    bad_light["lighting"] = "qmk_backlight"
    with pytest.raises(ValueError):
        gen_vial_def.validate_vial_json(bad_light)

    bad_matrix = copy.deepcopy(base)
    bad_matrix["matrix"] = {"rows": 4, "cols": 15}
    with pytest.raises(ValueError):
        gen_vial_def.validate_vial_json(bad_matrix)

    bad_order = copy.deepcopy(base)
    bad_order["customKeycodes"][0]["name"] = "BT_CH2"
    with pytest.raises(ValueError):
        gen_vial_def.validate_vial_json(bad_order)

    bad_dfu = copy.deepcopy(base)
    bad_dfu["customKeycodes"].append({"name": "RADIO_DFU", "title": "Bad", "shortName": "DFU"})
    with pytest.raises(ValueError):
        gen_vial_def.validate_vial_json(bad_dfu)

    bad_coord = copy.deepcopy(base)
    bad_coord["layouts"]["keymap"][0][0] = "0,Fn"
    with pytest.raises(ValueError, match="Malformed KLE coordinate"):
        gen_vial_def.validate_vial_json(bad_coord)

    bad_opt = copy.deepcopy(base)
    bad_opt["layouts"]["keymap"][0][0] = "0,0\n\n\n9,0"
    with pytest.raises(ValueError, match="out of bounds"):
        gen_vial_def.validate_vial_json(bad_opt)

    missing_unlock = copy.deepcopy(base)
    missing_unlock["layouts"]["keymap"][0][0] = "0,0\n\n\n0,0"
    with pytest.raises(ValueError, match="Unlock coords"):
        gen_vial_def.validate_vial_json(missing_unlock)


def test_qmk_settings_schema_parity() -> None:
    schema_path = (
        ROOT
        / "temp"
        / "ref-repo"
        / "lotlab-lot60ble"
        / "web"
        / "src"
        / "lib"
        / "qmk-settings-schema.ts"
    )
    if not schema_path.exists():
        pytest.skip("temp/ref-repo not present on checkout")
    schema_text = schema_path.read_text(encoding="utf-8")
    qsid_widths: dict[int, int] = {}
    for entry_match in re.finditer(r"\{[^{}]*qsid:\s*(\d+)[^{}]*\}", schema_text):
        block = entry_match.group(0)
        qsid = int(entry_match.group(1))
        width_match = re.search(r"width:\s*(\d+)", block)
        width = int(width_match.group(1)) if width_match else 1
        if qsid in qsid_widths:
            assert qsid_widths[qsid] == width
        qsid_widths[qsid] = width

    expected_qsids = {1: 1, 2: 2, 7: 2, 8: 1, 21: 4, 22: 1}
    for qsid, width in expected_qsids.items():
        assert qsid in qsid_widths
        assert qsid_widths[qsid] == width


def test_usb_id_single_source(tmp_path: pathlib.Path) -> None:
    data = _load_vial()
    assert gen_vial_def.parse_usb_id(data) == (int(data["vendorId"], 16), int(data["productId"], 16))
    hdr = gen_vial_def.emit_usb_id_header(0x1209, 0xBEEF)
    assert "#define USB_VID_RELEASE 0x1209U" in hdr
    assert "#define USB_PID_RELEASE 0xBEEFU" in hdr
    for key, bad in (
        ("vendorId", None),
        ("vendorId", 0x1209),
        ("productId", "0x0000"),
        ("productId", "0x10000"),
        ("productId", "zz"),
    ):
        broken = copy.deepcopy(data)
        if bad is None:
            del broken[key]
        else:
            broken[key] = bad
        with pytest.raises(ValueError):
            gen_vial_def.validate_vial_json(broken)

    custom = copy.deepcopy(data)
    custom["productId"] = "0x4D54"
    json_path = tmp_path / "v.json"
    json_path.write_text(json.dumps(custom), encoding="utf-8")
    usb_h = tmp_path / "usb_id.h"
    gen_vial_def.main([str(json_path), str(tmp_path / "vial_def.h"), "--usb-id-header", str(usb_h)])
    assert "#define USB_PID_RELEASE 0x4D54U" in usb_h.read_text(encoding="utf-8")

    built = ROOT / "firmware" / "mtkb60ble" / "stm32" / "src" / "protocol" / "usb_id.h"
    if not built.exists():
        pytest.skip("usb_id.h not generated yet")
    vid, pid = gen_vial_def.parse_usb_id(data)
    assert built.read_text(encoding="utf-8") == gen_vial_def.emit_usb_id_header(vid, pid)
