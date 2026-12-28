import json
import pathlib
import struct
import sys
import types

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "scripts"))

import bin2uf2
import kbdctl
import radio_image
from kbd import boards, cfw1, cfw2, radio, transport, uf2, via


def _resp(sub: int, body: bytes) -> bytes:
    return (bytes((0xFD, sub, 0x00)) + body).ljust(32, b"\x00")


def _dev(vid: int, pid: int, bcd: int, product: str, path: bytes, page: int = 0xFF60, usage: int = 0x61) -> dict:
    return {
        "vendor_id": vid,
        "product_id": pid,
        "release_number": bcd,
        "product_string": product,
        "usage_page": page,
        "usage": usage,
        "path": path,
    }


MTKB2 = _dev(0x1915, 0x520B, 0x9200, "MTKB60BLE", b"/hid/mtkb2")
MTKB1 = _dev(0x1915, 0x520B, 0x9103, "MTKB60BLE", b"/hid/mtkb1")
MTKB_TEST = _dev(0x1209, 0x0001, 0x9001, "MTKB60BLE", b"/hid/mtkbt")
DK_CFW1 = _dev(0x45D4, 0x0111, 0x9103, "DK6064", b"/hid/dk1")
DK_STOCK = _dev(0x45D4, 0x0111, 0x0001, "DK6064", b"/hid/dk0")
FOREIGN = _dev(0x1234, 0x5678, 0x0100, "Other", b"/hid/other")
NORDIC_OTHER = _dev(0x1915, 0x520B, 0x9200, "OtherBoard", b"/hid/nordic")
KBD_IF = _dev(0x1915, 0x520B, 0x9200, "MTKB60BLE", b"/hid/kbd", page=0x01, usage=0x06)


def _uf2(family: int, addrs: list[int], flags: int = 0x2000, size: int = 256) -> bytes:
    out = b""
    for i, addr in enumerate(addrs):
        blk = struct.pack("<IIIIIIII", uf2.UF2_MAGIC_START0, uf2.UF2_MAGIC_START1, flags, addr, size, i, len(addrs), family)
        blk = blk.ljust(508, b"\x00") + struct.pack("<I", uf2.UF2_MAGIC_END)
        out += blk
    return out


def test_board_matching_and_firmware_family() -> None:
    assert boards.MTKB60BLE.vid_pids >= {boards.load_vid_pid(boards.MTKB60BLE_VIAL_JSON), (0x1915, 0x520B)}
    assert boards.match_board(MTKB2) is boards.MTKB60BLE
    assert boards.match_board(DK_STOCK) is boards.DK6064
    assert boards.match_board(FOREIGN) is None
    assert boards.match_board(NORDIC_OTHER) is None
    assert boards.match_board(KBD_IF) is None
    assert boards.match_board({**MTKB2, "product_string": ""}) is boards.MTKB60BLE
    assert boards.firmware_family((0x1915, 0x520B), 0x9200) == boards.FAMILY_CFW2
    assert boards.firmware_family((0x1915, 0x520B), 0x9103) == boards.FAMILY_CFW1
    assert boards.firmware_family((0x45D4, 0x0111), 0x0001) == boards.FAMILY_STOCK
    assert boards.firmware_family(boards.TEST_VID_PID, 0x9001) == boards.FAMILY_CFW2
    assert boards.board_for_uf2_family(0xABCDF401) == [boards.MTKB60BLE]
    assert boards.board_for_uf2_family(0x57755A57) == [boards.DK6064]
    assert boards.board_for_uf2_family(0x1) == []


def test_target_selection() -> None:
    devices = [FOREIGN, KBD_IF, MTKB2, DK_CFW1]
    found = transport.find_targets(devices)
    assert [t.board.name for t in found] == ["mtkb60ble", "dk6064"]
    assert transport.select_target(devices, board="dk6064").family == boards.FAMILY_CFW1
    assert transport.select_target(devices, path="/hid/mtkb2").as_dict() == {
        "board": "mtkb60ble",
        "firmware": "cfw2",
        "vid_pid": "1915:520b",
        "bcd_device": "0x9200",
        "path": "/hid/mtkb2",
    }
    with pytest.raises(RuntimeError, match="Multiple"):
        transport.select_target(devices)
    with pytest.raises(RuntimeError, match="No matching"):
        transport.select_target([FOREIGN, KBD_IF])
    assert transport.select_target([MTKB_TEST]).family == boards.FAMILY_CFW2
    with pytest.raises(ValueError, match="32-byte"):
        transport.pad(b"\x00" * 33)


def test_hid_link_both_apis_drain_and_stale_replies() -> None:
    events: list[tuple] = []
    queue: list[bytes] = [b"\x99" * 32]

    class NewApi:
        def __init__(self, path: bytes) -> None:
            events.append(("open", path))

        def write(self, data: bytes) -> None:
            events.append(("write", data))

        def read(self, size: int, timeout: int) -> bytes:
            return queue.pop(0) if queue else b""

        def close(self) -> None:
            events.append(("close",))

    link = transport.HidLink(b"/hid/x", types.SimpleNamespace(Device=NewApi))
    assert events[0] == ("open", b"/hid/x") and not queue
    queue.extend([_resp(0x08, b""), _resp(0x01, b"\x02")])
    assert link.exchange(cfw2.build_status_req())[:4] == b"\xFD\x01\x00\x02"
    assert events[1] == ("write", b"\x00" + cfw2.build_status_req())
    queue.append(b"\xFF" * 32)
    assert link.exchange(cfw2.build_boot_req())[0] == 0xFF
    queue.append(b"\x06" + b"\x00" * 31)
    assert link.exchange(via.build_vial_id_req())[0] == 0x06
    queue.extend([b"\x55" * 32] * 4)
    with pytest.raises(RuntimeError, match="No reply matching"):
        link.exchange(cfw2.build_status_req())
    queue.append(b"\xFD\x01")
    with pytest.raises(RuntimeError, match="Short or timed-out"):
        link.exchange(cfw2.build_status_req())
    with pytest.raises(ValueError, match="32 bytes"):
        link.exchange(b"\xFD")
    link.close()
    assert events[-1] == ("close",)

    class OldApi:
        def open_path(self, path: bytes) -> None:
            events.append(("open_path", path))

        def write(self, data: bytes) -> None:
            pass

        def read(self, size: int, timeout: int) -> list[int]:
            return []

        def close(self) -> None:
            pass

    transport.HidLink(b"/hid/y", types.SimpleNamespace(device=OldApi))

    noisy_reads = 0

    class NoisyApi:
        def __init__(self, path: bytes) -> None:
            pass

        def read(self, size: int, timeout: int) -> bytes:
            nonlocal noisy_reads
            noisy_reads += 1
            return b"\xAA" * 32

        def close(self) -> None:
            pass

    transport.HidLink(b"/hid/noisy", types.SimpleNamespace(Device=NoisyApi))
    assert noisy_reads == transport.MAX_DRAIN_REPORTS
    assert events[-1] == ("open_path", b"/hid/y")


def test_cfw2_packet_builders_and_guards() -> None:
    assert cfw2.build_status_req()[:2] == b"\xFD\x01" and len(cfw2.build_status_req()) == 32
    assert cfw2.build_mode_req(None)[:3] == b"\xFD\x02\xFF"
    assert cfw2.build_mode_req(2)[:3] == b"\xFD\x02\x02"
    with pytest.raises(ValueError):
        cfw2.build_mode_req(3)
    pwr = cfw2.build_set_power_req(100, 600, 30, 0x05, 8, 0)
    assert struct.unpack_from("<BBHHHBBB", pwr, 0) == (0xFD, 0x03, 100, 600, 30, 5, 8, 0)
    with pytest.raises(ValueError):
        cfw2.build_set_power_req(5, 600, 30, 7)
    with pytest.raises(ValueError):
        cfw2.build_set_power_req(50, 600, 30, 7, debounce_ms=25)
    assert cfw2.build_ble_cmd_req(0x04)[:3] == b"\xFD\x04\x04"
    with pytest.raises(ValueError):
        cfw2.build_ble_cmd_req(0x0E)
    assert cfw2.build_battery_req(fresh=True)[:3] == b"\xFD\x08\x01"
    assert cfw2.build_fault_req()[:2] == b"\xFD\x09"
    assert cfw2.build_led_test_req(3, 500)[:5] == b"\xFD\x0A\x03\xF4\x01"
    with pytest.raises(ValueError):
        cfw2.build_led_test_req(0, 500)
    assert cfw2.build_boot_req()[:2] == b"\xFD\xB0"
    assert cfw2.build_reboot_req()[:2] == b"\xFD\xB1"
    assert cfw2.build_version_req()[:2] == b"\xFD\x10"


def _cfw2_fake(pkt: bytes) -> bytes:
    if pkt[0] == 0x01:
        return b"\x01\x00\x09".ljust(32, b"\x00")
    if pkt[0] == 0x02:
        return b"\x02\x01\x00\x00\x10\x00".ljust(32, b"\x00")
    if pkt[0] == 0xFE:
        return struct.pack("<I", 6).ljust(4, b"\x00") + b"UIDBYTES" + b"\x00" * 20
    sub = pkt[1]
    if sub == 0x01:
        body = struct.pack("<BBBBBBBHHH", 2, 0x15, 2, 16, 7, 1, 4, 50, 300, 20)
        body += struct.pack("<IHHII", 120, 3, 1, 77, 99)
        return _resp(0x01, body)
    if sub == 0x02:
        return _resp(0x02, bytes((2, 0)))
    if sub == 0x03:
        return _resp(0x03, pkt[2:12])
    if sub == 0x08:
        return _resp(0x08, struct.pack("<BBBHHIH", 85, 80, 1, 3250, 1550, 12, 4))
    if sub == 0x09:
        return _resp(0x09, struct.pack("<IIII", 0xFA170001, 3, 0x08011234, 5))
    if sub == 0x0A:
        return _resp(0x0A, pkt[2:5])
    if sub == 0x10:
        return _resp(0x10, bytes((2, 1, 0)) + b"abc1234\x00" + struct.pack("<H", 0x9210))
    if sub in (0xB0, 0xB1):
        return _resp(sub, b"")
    return b"\xFF" * 32


def test_cfw2_commands_and_locked_errors() -> None:
    st = cfw2.cmd_status(_cfw2_fake)
    assert st["state"] == "BLE_ACTIVE" and st["sysclk_mhz"] == 16
    assert st["ble_tx_frames"] == 77 and st["uart_rx_total"] == 99 and st["unlocked"] is False
    assert cfw2.cmd_mode(_cfw2_fake, "ble")["override"] == "force_ble"
    assert cfw2.cmd_set_power(_cfw2_fake, 75, 450, 25, 3, 6, 1) == {
        "light_stop_ms": 75,
        "deep_sleep_sec": 450,
        "ble_wake_ms": 25,
        "led_flags": 3,
        "debounce_ms": 6,
        "debounce_flags": 1,
    }
    batt = cfw2.cmd_battery(_cfw2_fake, fresh=True)
    assert batt["pct"] == 85 and batt["vdda_mv"] == 3250 and batt["calibrated"] is True
    flt = cfw2.cmd_fault(_cfw2_fake)
    assert flt["consecutive_faults"] == 1 and flt["pc"] == "0x08011234"
    assert cfw2.cmd_led_test(_cfw2_fake, 2, 250) == {"mask": 2, "duration_ms": 250}
    assert cfw2.cmd_boot(_cfw2_fake) == {"bootloader_jump": True}
    assert cfw2.cmd_reboot(_cfw2_fake) == {"reboot": True}
    ver = cfw2.cmd_version(_cfw2_fake)
    assert ver == {"version": "2.1.0_cfw", "version_tuple": [2, 1, 0], "git_hash": "abc1234", "bcd_device": "0x9210"}
    assert cfw2.supports_reboot(ver)
    assert not cfw2.supports_reboot({"version_tuple": [2, 0, 0]})
    with pytest.raises(RuntimeError, match="0xFF"):
        cfw2.cmd_boot(lambda _: b"\xFF" * 32)
    with pytest.raises(RuntimeError, match="Unexpected response header"):
        cfw2.cmd_status(lambda _: _resp(0x02, b""))


def test_cfw1_decoders() -> None:
    status = struct.pack(cfw1.STATUS_FMT, 1, 4, 1, 0, 2, 1, 16, 5, 50, 300, 20, 9, 2, 33, 44, 3, 7)
    st = cfw1.decode_status_resp(b"\xFD\x01" + status)
    assert st["schema"] == 1 and st["state"] == "SOFT_LOCK" and st["override"] == "force_ble"
    assert st["active_is_usb"] is False and st["uart_rx_total"] == 44 and st["last_wake_src"] == 7
    ver = cfw1.decode_version_resp(_resp(0x10, bytes((1, 0, 3, 4, 6, 1)) + struct.pack(">I", 0xDEADBEEF) + b"\x01cfw"))
    assert ver["version"] == "1.0.3_cfw" and ver["host_mode"] == "via" and ver["git_hash"] == "deadbeef"
    assert ver["dirty"] is True and ver["nv_version"] == 4
    with pytest.raises(RuntimeError, match="cfw"):
        cfw1.decode_version_resp(_resp(0x10, b""))
    batt = cfw1.decode_battery_resp(_resp(0x08, struct.pack(cfw1.BATTERY_FMT, 15, 100, 0, 3200, 1500, 9, 15)))
    assert batt["pct"] == 15 and batt["vdda_mv"] == 3200 and batt["sample_count"] == 9
    with pytest.raises(RuntimeError, match="unsupported"):
        cfw1.cmd_battery(lambda _: b"\xFD\x08\xFF" + b"\x00" * 29)
    assert cfw1.build_boot_req()[:2] == b"\xFD\xB0"
    assert cfw1.cmd_boot(lambda _: _resp(0xB0, b"")) == {"bootloader_jump": True}


def test_via_identity_and_unlock() -> None:
    ident = via.read_identity(_cfw2_fake)
    assert ident == {"via_protocol": "0x0009", "vial_protocol": 6, "vial_uid": b"UIDBYTES".hex(), "uptime_ms": 0x1000}
    assert via.decode_vial_id(b"\xFF" * 32) == {"vial_protocol": None, "vial_uid": None}
    assert via.decode_uptime(b"\xFF" * 32) is None
    with pytest.raises(RuntimeError, match="VIA protocol"):
        via.decode_protocol(b"\xFF" * 32)
    assert via.build_bootloader_req()[:1] == b"\x0B"
    assert via.build_lock_req()[:2] == b"\xFE\x08"

    status = bytes((0, 0, 0, 0, 2, 13)) + b"\xFF" * 26
    polls = iter([(0, 1, 20), (0, 1, 5), (1, 0, 0)])
    sent: list[bytes] = []
    shown: list = []

    def fake(pkt: bytes) -> bytes:
        sent.append(pkt[:2])
        if pkt[1] == 0x05:
            return status
        if pkt[1] == 0x07:
            return bytes(next(polls)).ljust(32, b"\x00")
        return b"\x00" * 32

    assert via.unlock(fake, 5.0, lambda _: None, shown.append) == {"unlocked": True}
    assert shown == [[(0, 0), (2, 13)]]
    assert sent[:2] == [b"\xFE\x05", b"\xFE\x06"]
    assert via.unlock(lambda _: b"\x01" + b"\x00" * 31, 1.0, lambda _: None, shown.append) == {"unlocked": True}
    with pytest.raises(RuntimeError, match="timed out"):
        via.unlock(lambda p: status if p[1] == 0x05 else b"\x00" * 32, 0.3, lambda _: None, lambda _: None)


def test_uf2_validate_find_backup_copy(tmp_path: pathlib.Path) -> None:
    good = _uf2(0xABCDF401, [0x08010000, 0x08010100])
    assert uf2.uf2_family(good) == 0xABCDF401
    assert uf2.validate(good, boards.PLUM) == 2
    assert uf2.validate(good[512:] + good[:512], boards.PLUM) == 2
    app = struct.pack("<II", 0x2000FBF0, 0x08010101).ljust(1000, b"\xAA")
    for sp_last in (True, False):
        packed = bin2uf2.pack_uf2(app, sp_last=sp_last)
        assert uf2.uf2_family(packed) == boards.PLUM.family_id
        assert uf2.validate(packed, boards.PLUM) == 4
    with pytest.raises(ValueError, match="family"):
        uf2.validate(good, boards.TINYUF2)
    with pytest.raises(ValueError, match="family"):
        uf2.validate(_uf2(0xABCDF401, [0x08010000], flags=0), boards.PLUM)
    with pytest.raises(ValueError, match="payload size"):
        uf2.validate(_uf2(0xABCDF401, [0x08010000], size=0), boards.PLUM)
    with pytest.raises(ValueError, match="payload size"):
        uf2.validate(_uf2(0xABCDF401, [0x08010000], size=477), boards.PLUM)
    with pytest.raises(ValueError, match="outside"):
        uf2.validate(_uf2(0xABCDF401, [0x08008000]), boards.PLUM)
    with pytest.raises(ValueError, match="payload size"):
        uf2.validate(_uf2(0xABCDF401, [0x08010000], size=0), boards.PLUM)
    with pytest.raises(ValueError, match="payload size"):
        uf2.validate(_uf2(0xABCDF401, [0x08010000], size=477), boards.PLUM)
    with pytest.raises(ValueError, match="outside"):
        uf2.validate(_uf2(0x57755A57, [0x08020000]), boards.TINYUF2)
    with pytest.raises(ValueError, match="size"):
        uf2.validate(good[:100], boards.PLUM)
    with pytest.raises(ValueError, match="magic"):
        uf2.validate(b"\x00" * 512, boards.PLUM)
    with pytest.raises(ValueError, match="sequence"):
        uf2.validate(_uf2(0xABCDF401, [0x08010000]) * 2, boards.PLUM)
    with pytest.raises(ValueError, match="shorter"):
        uf2.uf2_family(b"")

    root = tmp_path / "Volumes"
    (root / "Disk").mkdir(parents=True)
    drive = root / "STM32F4Plum"
    drive.mkdir()
    (drive / "plum_uf2.txt").write_text("x")
    (drive / "CURRENT.UF2").write_bytes(good)
    (drive / ".hidden").write_text("x")
    assert uf2.find_drive(boards.PLUM, [tmp_path / "missing", root]) == drive
    assert uf2.find_drive(boards.TINYUF2, [root]) is None
    assert uf2.backup_drive(drive, tmp_path / "bk") == ["CURRENT.UF2", "plum_uf2.txt"]
    image = tmp_path / "fw.uf2"
    image.write_bytes(good)
    assert uf2.copy_image(image, drive) is True and (drive / "fw.uf2").read_bytes() == good
    assert uf2.copy_image(image, tmp_path / "gone") is False

    seen = iter([None, None, drive])
    assert uf2.wait_drive(boards.PLUM, 5.0, lambda _: None, finder=lambda _: next(seen)) == drive
    assert uf2.wait_drive(boards.PLUM, 1.0, lambda _: None, finder=lambda _: None) is None
    assert uf2.wait_drive(boards.PLUM, 1.0, lambda _: None, present=False, finder=lambda _: None) is None


class FakeLink:
    def __init__(self, handler) -> None:
        self.handler = handler
        self.sent: list[bytes] = []
        self.closed = False

    def exchange(self, packet: bytes) -> bytes:
        self.sent.append(packet)
        return self.handler(packet)

    def close(self) -> None:
        self.closed = True


def _deps(devices: list[dict], handler, logs: list[str] | None = None, finder=None) -> tuple[kbdctl.Deps, list]:
    links: list[FakeLink] = []

    def open_link(path: bytes) -> FakeLink:
        links.append(FakeLink(handler))
        return links[-1]

    deps = kbdctl.Deps(
        enumerate=lambda: devices,
        open_link=open_link,
        sleep=lambda _: None,
        find_drive=finder or (lambda _: None),
        log=(logs.append if logs is not None else lambda _: None),
    )
    return deps, links


def _run(argv: list[str], deps: kbdctl.Deps, capsys: pytest.CaptureFixture[str]) -> tuple[int, object]:
    rc = kbdctl.main(argv, deps)
    cap = capsys.readouterr()
    return rc, json.loads(cap.out if rc == 0 else cap.err)


def test_kbdctl_cfw2_commands(capsys: pytest.CaptureFixture[str]) -> None:
    deps, links = _deps([MTKB2, FOREIGN], _cfw2_fake)
    rc, out = _run(["list"], deps, capsys)
    assert rc == 0 and [d["board"] for d in out] == ["mtkb60ble"]
    rc, out = _run(["info"], deps, capsys)
    assert rc == 0 and out["version"]["version"] == "2.1.0_cfw" and out["via_protocol"] == "0x0009"
    assert links[-1].closed
    for argv, key in (
        (["status"], "state"),
        (["battery", "--fresh"], "pct"),
        (["fault"], "pc"),
        (["mode", "usb"], "override"),
        (["led-test"], "mask"),
        (["version"], "version"),
        (["reboot"], "reboot"),
        (["boot"], "bootloader_jump"),
        (["unlock"], "unlocked"),
    ):
        rc, out = _run(argv, deps, capsys)
        assert rc == 0 and key in out, argv
    rc, out = _run(
        ["set-power", "--light-stop-ms", "60", "--deep-sleep-sec", "300", "--ble-wake-ms", "20", "--led-flags", "7"],
        deps,
        capsys,
    )
    assert rc == 0 and out["light_stop_ms"] == 60

    def old_version(pkt: bytes) -> bytes:
        if pkt[:2] == b"\xFD\x10":
            return _resp(0x10, bytes((2, 0, 0)) + b"\x00" * 8 + struct.pack("<H", 0x9200))
        return _cfw2_fake(pkt)

    deps_old, _ = _deps([MTKB2], old_version)
    rc, out = _run(["reboot"], deps_old, capsys)
    assert rc == 1 and ">= 2.0.1_cfw" in out["error"]

    deps_locked, _ = _deps([MTKB2], lambda p: b"\xFF" * 32 if p[:2] == b"\xFD\xB0" else _cfw2_fake(p))
    rc, out = _run(["boot"], deps_locked, capsys)
    assert rc == 1 and "--unlock" in out["error"]

    logs: list[str] = []
    unlock_status = bytes((0, 0, 0, 0, 2, 13)) + b"\xFF" * 26

    def needs_unlock(pkt: bytes) -> bytes:
        if pkt[:2] == b"\xFE\x05":
            return unlock_status
        if pkt[:2] == b"\xFE\x07":
            return b"\x01" + b"\x00" * 31
        return _cfw2_fake(pkt)

    deps_unlock, links_u = _deps([MTKB2], needs_unlock, logs)
    rc, out = _run(["boot", "--unlock"], deps_unlock, capsys)
    assert rc == 0 and "row 2 col 13" in logs[0]
    assert [p[:2] for p in links_u[-1].sent] == [b"\xFE\x05", b"\xFE\x06", b"\xFE\x07", b"\xFD\xB0"]

    deps_none, _ = _deps([], _cfw2_fake)
    rc, out = _run(["status"], deps_none, capsys)
    assert rc == 1 and "No matching" in out["error"]
    with pytest.raises(SystemExit):
        kbdctl.main(["mode", "wifi"], deps)


def _name_fake(locked: bool = False, radio: bool = True, keep: bool = True):
    state = {"stored": b"", "known": False}

    def fake(pkt: bytes) -> bytes:
        if pkt[:2] != b"\xFD\x12":
            return _cfw2_fake(pkt)
        if pkt[2] == 0xFF:
            return _resp(0x12, b"\x01" + state["stored"] if state["known"] else b"\x00")
        if pkt[2] == 1:
            if locked:
                return b"\xFF" * 32
            if keep:
                state["stored"] = pkt[4 : 4 + pkt[3]]
        state["known"] = radio
        return _resp(0x12, b"")

    return fake


def test_kbdctl_ble_name(capsys: pytest.CaptureFixture[str]) -> None:
    deps, links = _deps([MTKB2], _name_fake())
    assert _run(["ble-name"], deps, capsys) == (0, {"ble_name": "", "default": True})
    assert _run(["ble-name", "Bàn phím"], deps, capsys) == (0, {"ble_name": "Bàn phím", "default": False})
    assert links[-1].sent[1][:4] == bytes((0xFD, 0x12, 0x01, 10))
    assert _run(["ble-name", "--clear"], deps, capsys) == (0, {"ble_name": "", "default": True})
    for bad in ("x" * 17, "a\x07b", "a\u200bb"):
        opened = len(links)
        rc, out = _run(["ble-name", bad], deps, capsys)
        assert rc == 1 and "BLE name" in out["error"]
        assert len(links) == opened
    for fake, text in (
        (_name_fake(locked=True), "--unlock"),
        (_name_fake(radio=False), "did not answer"),
        (_name_fake(keep=False), "did not keep"),
        (lambda p: b"\xFF" * 32 if p[:2] == b"\xFD\x12" else _cfw2_fake(p), "does not support"),
    ):
        deps_bad, _ = _deps([MTKB2], fake)
        rc, out = _run(["ble-name", "Desk"], deps_bad, capsys)
        assert rc == 1 and text in out["error"]


def _radio_update(board: int = 1, version: tuple[int, int, int] = (2, 3, 0), size: int = 1001) -> bytes:
    app = struct.pack("<II", 0x20004000, radio_image.APP_BASE + 0xC1) + bytes(i * 7 % 256 for i in range(size - 8))
    return radio_image.build_update(app, board, version)


class FakeRadio:
    def __init__(self, board: int = 1, loader: bool = True, starts: bool = True, lose: int = 0, error: int = 0) -> None:
        self.board, self.loader, self.starts, self.lose, self.error = board, loader, starts, lose, error
        self.state, self.answer = 0, (0, b"")
        self.info: list[int] | None = [board, 2, 2, 0, 2]
        self.known = False
        self.header, self.data, self.locked = b"", bytearray(), False

    def loader_msg(self, msg: int, body: bytes) -> bytes:
        if msg == 2:
            self.header, self.data, self.info = body, bytearray(), None
            return bytes((self.error,))
        if msg == 3:
            offset = int.from_bytes(body[:2], "little") * 4
            assert offset == len(self.data)
            self.data += body[2:]
            return b"\x00" + (len(self.data) // 4).to_bytes(2, "little")
        if msg == 5 and self.starts:
            self.info = [self.board, *self.header[5:8], 1]
        return b"\x00"

    def __call__(self, pkt: bytes) -> bytes:
        if pkt[:2] != b"\xFD\x13":
            return _cfw2_fake(pkt)
        op = pkt[2]
        if op in (1, 2, 3) and self.locked:
            return b"\xFF" * 32
        if op == 0:
            self.known = self.info is not None and self.state == 0
        elif op == 1:
            self.state = 2 if self.loader else 1
            self.answer = (1, bytes((0, 1, self.board, 2, 2, 2, 0))) if self.loader else (0, b"")
        elif op == 2 and self.info is not None:
            self.info[4] = 2
        elif op == 3:
            self.answer = (0, b"")
            if self.lose > 0:
                self.lose -= 1
            else:
                self.answer = (pkt[3], self.loader_msg(pkt[3], pkt[5 : 5 + pkt[4]]))
        elif op == 4:
            self.state = 0
        elif op == 0xFF:
            kind, body = self.answer
            info = bytes((1, *self.info)) if self.known and self.info is not None else b"\x00"
            return _resp(0x13, bytes((self.state, kind, len(body))) + body.ljust(16, b"\x00") + info)
        return _resp(0x13, b"")


def test_radio_image_format(tmp_path: pathlib.Path) -> None:
    data = _radio_update()
    image = radio_image.parse_update(data)
    assert (image.board, image.version, len(image.app)) == (1, (2, 3, 0), 1004)
    for i in (0, 4, 9, 16, 20, len(data) - 1):
        bad = bytearray(data)
        bad[i] ^= 1
        with pytest.raises(ValueError):
            radio_image.parse_update(bytes(bad))
    for bad_data in (b"", data[:-4], data + b"\x00" * 4):
        with pytest.raises(ValueError):
            radio_image.parse_update(bad_data)
    with pytest.raises(ValueError):
        radio_image.build_update(struct.pack("<II", 0x20004000, 0x1B0C1) + b"\x00" * 500, 1, (2, 0, 0))

    header = (boards.ROOT / "firmware/common/nrf51/src/radio_image.h").read_text()
    for name, value in (
        ("RADIO_LOADER_BASE", radio_image.LOADER_BASE),
        ("RADIO_LOADER_SIZE", radio_image.LOADER_SIZE),
        ("RADIO_APP_BASE", radio_image.APP_BASE),
        ("RADIO_APP_MAX", radio_image.APP_MAX),
        ("RADIO_RECORD_ADDR", radio_image.RECORD_ADDR),
        ("RADIO_IMAGE_MAGIC", radio_image.IMAGE_MAGIC),
        ("RADIO_CONFIRM_MAGIC", radio_image.CONFIRM_MAGIC),
    ):
        assert f"#define {name} 0x{value:X}UL\n" in header
    for name, board_id in radio.BOARD_IDS.items():
        board_header = boards.ROOT / "firmware" / name / "nrf51/src/board_nrf51.h"
        assert radio_image.read_board_header(board_header)[0] == board_id

    loader = struct.pack("<II", 0x20004000, radio_image.LOADER_BASE + 0xC1) + b"\x11" * 300
    (tmp_path / "l.bin").write_bytes(loader)
    (tmp_path / "a.bin").write_bytes(image.app)
    sys.argv = [
        "radio_image.py", "--loader", str(tmp_path / "l.bin"), "--app", str(tmp_path / "a.bin"),
        "--board-header", str(boards.ROOT / "firmware/dk6064/nrf51/src/board_nrf51.h"),
        "--update", str(tmp_path / "u.upd"), "--hex", str(tmp_path / "f.hex"),
    ]
    assert radio_image.main() == 0
    memory, upper = {}, 0
    for line in (tmp_path / "f.hex").read_text().splitlines():
        raw = bytes.fromhex(line[1:])
        assert sum(raw) % 256 == 0
        if raw[3] == 4:
            upper = int.from_bytes(raw[4:6], "big") << 16
        elif raw[3] == 0:
            memory.update({upper + int.from_bytes(raw[1:3], "big") + i: b for i, b in enumerate(raw[4:-1])})
    update = radio_image.parse_update((tmp_path / "u.upd").read_bytes())
    for base, want in (
        (radio_image.LOADER_BASE, loader),
        (radio_image.APP_BASE, update.app),
        (radio_image.RECORD_ADDR, update.header + struct.pack("<I", radio_image.CONFIRM_MAGIC)),
    ):
        assert bytes(memory.pop(base + i) for i in range(len(want))) == want
    assert not memory


def test_kbdctl_radio(tmp_path: pathlib.Path, capsys: pytest.CaptureFixture[str]) -> None:
    good, other, damaged = tmp_path / "good.upd", tmp_path / "other.upd", tmp_path / "bad.upd"
    good.write_bytes(_radio_update())
    other.write_bytes(_radio_update(board=2))
    damaged.write_bytes(_radio_update()[:-4])

    fake = FakeRadio(lose=2)
    deps, links = _deps([MTKB2], fake)
    assert _run(["radio-info"], deps, capsys) == (0, {"board_id": 1, "version": "2.2.0", "image": "confirmed"})
    rc, out = _run(["radio-flash", str(good)], deps, capsys)
    assert rc == 0 and out["before"]["version"] == "2.2.0"
    assert out["after"] == {"board_id": 1, "version": "2.3.0", "image": "confirmed"}
    assert fake.header + bytes(fake.data) == good.read_bytes() and fake.state == 0

    opened = len(links)
    rc, out = _run(["radio-flash", str(damaged)], deps, capsys)
    assert rc == 1 and "damaged" in out["error"] and len(links) == opened
    locked = FakeRadio()
    locked.locked = True
    wrong = FakeRadio(board=2)
    for radio_fake, path, text in (
        (FakeRadio(), other, "not for mtkb60ble"),
        (wrong, good, "another board"),
        (locked, good, "--unlock"),
        (FakeRadio(loader=False), good, "loader did not answer"),
        (FakeRadio(starts=False), good, "did not start"),
        (FakeRadio(error=3), good, "size is wrong"),
        (FakeRadio(lose=99), good, "stopped answering"),
        (lambda p: b"\xFF" * 32 if p[:2] == b"\xFD\x13" else _cfw2_fake(p), good, "no radio update support"),
    ):
        deps_bad, _ = _deps([MTKB2], radio_fake)
        rc, out = _run(["radio-flash", str(path)], deps_bad, capsys)
        assert rc == 1 and text in out["error"], text
        if isinstance(radio_fake, FakeRadio):
            assert radio_fake.state == 0
    assert wrong.header == b""


def test_kbdctl_cfw1_and_stock(capsys: pytest.CaptureFixture[str]) -> None:
    status = struct.pack(cfw1.STATUS_FMT, 1, 0, 1, 1, 0, 0, 48, 7, 50, 300, 20, 0, 0, 0, 0, 1, 0)

    def handler(pkt: bytes) -> bytes:
        if pkt[:2] == b"\xFD\x01":
            return b"\xFD\x01" + status
        if pkt[:2] == b"\xFD\x10":
            return _resp(0x10, bytes((1, 0, 3, 4, 6, 0)) + b"\x00" * 4 + b"\x00cfw")
        if pkt[:2] == b"\xFD\x08":
            return _resp(0x08, struct.pack(cfw1.BATTERY_FMT, 100, 0, 0, 3300, 1500, 1, 100))
        if pkt[:2] == b"\xFD\xB0":
            return _resp(0xB0, b"")
        return _cfw2_fake(pkt)

    deps, links = _deps([DK_CFW1], handler)
    rc, out = _run(["status"], deps, capsys)
    assert rc == 0 and out["state"] == "USB_ACTIVE" and out["sysclk_mhz"] == 48
    rc, out = _run(["info"], deps, capsys)
    assert rc == 0 and out["board"] == "dk6064" and out["version"]["version"] == "1.0.3_cfw"
    rc, out = _run(["battery"], deps, capsys)
    assert rc == 0 and out["vdda_mv"] == 3300
    rc, out = _run(["unlock"], deps, capsys)
    assert out == {"unlocked": True}
    rc, out = _run(["boot"], deps, capsys)
    assert rc == 0 and links[-1].sent[-1][:2] == b"\xFD\xB0"
    rc, out = _run(["fault"], deps, capsys)
    assert rc == 1 and "not supported by dk6064 cfw1" in out["error"]
    rc, out = _run(["reboot"], deps, capsys)
    assert rc == 1 and "needs dk6064 firmware" in out["error"]

    old_build = _dev(0x45D4, 0x0111, 0x9040, "DK6064", b"/hid/dk04")
    deps_old, _ = _deps([old_build], lambda p: _resp(0x10, b"") if p[:2] == b"\xFD\x10" else handler(p))
    rc, out = _run(["info"], deps_old, capsys)
    assert rc == 0 and "cfw" in out["version"]["error"]

    logs: list[str] = []

    def stock(pkt: bytes) -> bytes:
        if pkt[0] == 0x0B:
            raise RuntimeError("Short or timed-out HID response (0 bytes)")
        return _cfw2_fake(pkt)

    deps_stock, links_s = _deps([DK_STOCK], stock, logs)
    rc, out = _run(["boot"], deps_stock, capsys)
    assert rc == 0 and out == {"bootloader_jump": "requested"} and "hold ESC" in logs[0]
    assert links_s[-1].sent[-1][:1] == b"\x0B"
    rc, out = _run(["version"], deps_stock, capsys)
    assert rc == 1 and "stock" in out["error"]
    rc, out = _run(["info"], deps_stock, capsys)
    assert rc == 0 and out["version"] is None
    rc, out = _run(["status"], deps_stock, capsys)
    assert rc == 1


def test_kbdctl_flash_flow(tmp_path: pathlib.Path, capsys: pytest.CaptureFixture[str]) -> None:
    image = tmp_path / "mtkb60ble.uf2"
    image.write_bytes(_uf2(0xABCDF401, [0x08010000]))
    drive = tmp_path / "STM32F4Plum"
    drive.mkdir()
    (drive / "PLUM_UF2.TXT").write_text("x")
    (drive / "CURRENT.UF2").write_bytes(b"old")
    state = {"mounted": False, "boots": 0, "polls": 0}

    def finder(_bl):
        if state["mounted"] and (drive / image.name).exists():
            state["mounted"] = False
        return drive if state["mounted"] else None

    def handler(pkt: bytes) -> bytes:
        if pkt[:2] == b"\xFD\xB0":
            state["boots"] += 1
            state["mounted"] = True
        return _cfw2_fake(pkt)

    devices: list[dict] = [MTKB2]
    deps, _ = _deps(devices, handler, finder=finder)
    backup = tmp_path / "bk"
    rc, out = _run(["flash", str(image), "--backup", str(backup)], deps, capsys)
    assert rc == 0, out
    assert state["boots"] == 1 and out["blocks"] == 1 and out["copy_clean"] is True
    assert out["backup"]["files"] == ["CURRENT.UF2", "PLUM_UF2.TXT"]
    assert (backup / "CURRENT.UF2").read_bytes() == b"old"
    assert out["keyboard"]["bcd_device"] == "0x9200"

    (drive / image.name).unlink()
    state["mounted"] = True
    rc, out = _run(["flash", str(image), "--no-backup"], deps, capsys)
    assert rc == 0 and state["boots"] == 1 and "backup" not in out

    dk_image = tmp_path / "dk.uf2"
    dk_image.write_bytes(_uf2(0x57755A57, [0x08010000]))
    rc, out = _run(["--board", "mtkb60ble", "flash", str(dk_image)], deps, capsys)
    assert rc == 1 and "exactly one board" in out["error"]

    bad = tmp_path / "bad.uf2"
    bad.write_bytes(_uf2(0xABCDF401, [0x08000000]))
    rc, out = _run(["flash", str(bad)], deps, capsys)
    assert rc == 1 and "outside" in out["error"]

    devices.clear()
    rc, out = _run(["flash", str(image)], deps, capsys)
    assert rc == 1 and "No matching" in out["error"]

    deps_nodrive, _ = _deps([MTKB2], _cfw2_fake)
    rc, out = _run(["flash", str(image)], deps_nodrive, capsys)
    assert rc == 1 and "did not appear" in out["error"]
    rc, out = _run(["boot", "--wait"], deps_nodrive, capsys)
    assert rc == 1 and "did not appear" in out["error"]
