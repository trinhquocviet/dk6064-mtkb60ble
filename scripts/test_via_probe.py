#!/usr/bin/env python3
"""Host unit tests for scripts/via_probe.py and scripts/gen_via_def.py."""
from __future__ import annotations

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))

import gen_via_def  # noqa: E402
import via_probe  # noqa: E402


def _pad(b: list[int]) -> bytes:
    return bytes(b) + b"\x00" * (32 - len(b))


def test_via_9_probe() -> None:
    def fake_xfer(pkt: list[int]) -> bytes:
        cmd = pkt[0]
        if cmd == 0x01:
            return _pad([0x01, 0x00, 0x09])
        if cmd == 0x11:
            return _pad([0x11, 5])
        if cmd == 0x02 and pkt[1] == 0x02:
            return _pad([0x02, 0x02, 0, 0, 0, 0])
        if cmd in (0x0C, 0x0D):
            return _pad([cmd, 0, 0])
        if cmd == 0x12:
            return _pad(pkt[:4])
        if cmd == 0x02 and pkt[1] == 0x03:
            return _pad([0x02, 0x03] + [0] * 10)
        raise AssertionError(f"Unexpected cmd {pkt}")

    assert via_probe.probe_via(fake_xfer, 9, 5, 15) == []


def test_via_13_probe_and_errors() -> None:
    def fake_xfer(pkt: list[int]) -> bytes:
        cmd = pkt[0]
        if cmd == 0x01:
            return _pad([0x01, 0x00, 0x0D])
        if cmd == 0x11:
            return _pad([0x11, 5])
        if cmd == 0x02 and pkt[1] == 0x02:
            return _pad([0x02, 0x02, 0, 0, 0, 0])
        if cmd in (0x0C, 0x0D):
            return _pad([cmd, 0, 0])
        if cmd == 0x12:
            return _pad(pkt[:4])
        if cmd == 0x02 and pkt[1] == 0x03:
            return _pad([0x02, 0x03, pkt[2]])
        if cmd == 0x02 and pkt[1] == 0x04:
            return _pad([0x02, 0x04, 0x00, 0x01, 0x00, 0x00])
        if cmd == 0x02 and pkt[1] == 0x06:
            return _pad([0x02, 0x06, 0x00, 0x00, 0x00, 0x08])
        raise AssertionError(f"Unexpected cmd {pkt}")

    assert via_probe.probe_via(fake_xfer, 13, 5, 15) == []

    def bad_echo(pkt: list[int]) -> bytes:
        if pkt[0] == 0x01:
            return _pad([0xFF, 0x00, 0x09])
        return _pad(pkt[:4])

    errs = via_probe.probe_via(bad_echo, 9, 5, 15)
    assert any("Echo mismatch" in e for e in errs)


def test_vial_probe() -> None:
    def fake_xfer(pkt: list[int]) -> bytes:
        if pkt[0] == 0x01:
            return _pad([0x01, 0x00, 0x09])
        if pkt[0] == 0xFE and pkt[1] == 0x00:
            return _pad([5, 0, 0, 0, 0xDC, 0xAB, 0xBA, 0xF3, 0x1D, 0x30, 0x01, 0x8F])
        if pkt[0] == 0xFE and pkt[1] == 0x01:
            return _pad([64, 0, 0, 0])
        if pkt[0] == 0xFE and pkt[1] == 0x02:
            return _pad([])
        if pkt[0] == 0xFE and pkt[1] == 0x09:
            return b"\xFF" * 32
        if pkt[0] == 0xFE and pkt[1] == 0x0D:
            return _pad([])
        raise AssertionError(f"Unexpected cmd {pkt}")

    assert via_probe.probe_vial(fake_xfer) == []


def test_gen_via_def() -> None:
    for rel in (
        "firmware/dk6064/vial/dk6064.vial.json",
        "firmware/mtkb60ble/vial/mtkb60ble.vial.json",
    ):
        vial_json = json.loads((ROOT / rel).read_text(encoding="utf-8"))
        v2 = gen_via_def.build_via_definition(vial_json, "v2")
        v3 = gen_via_def.build_via_definition(vial_json, "v3")
        assert "lighting" in v2
        assert "lighting" not in v3
        assert v3.get("keycodes") == []
        assert set(v2.keys()).issubset(set(gen_via_def.V2_FIELDS))


def main() -> int:
    test_via_9_probe()
    test_via_13_probe_and_errors()
    test_vial_probe()
    test_gen_via_def()
    print("ALL VIA PROBE & DEF TESTS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
