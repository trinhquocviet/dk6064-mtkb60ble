#!/usr/bin/env python3
"""Read-only VIA / Vial HID protocol probe for DK6064 and MTKB60BLE."""
from __future__ import annotations

import argparse
import glob
import os
import select
import struct
import sys
import time
from pathlib import Path
from typing import Callable

BOARDS = {
    "dk6064": {"vid": 0x45D4, "pid": 0x0111, "rows": 5, "cols": 15},
    "mtkb60ble": {"vid": 0x1915, "pid": 0x520B, "rows": 5, "cols": 15},
}
RAW_HID_USAGE_PAGE = 0xFF60
FORBIDDEN_CMDS = {0x05, 0x0A, 0x0B, 0x13}


def find_raw_hid(vid: int, pid: int) -> str:
    vid_hex = f"{vid:04X}"
    pid_hex = f"{pid:04X}"
    for hidraw in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        uevent = Path(hidraw, "device/uevent")
        if not uevent.exists():
            continue
        text = uevent.read_text(errors="ignore").upper()
        if vid_hex in text and pid_hex in text:
            b_if = Path(hidraw, "device/../bInterfaceNumber")
            if b_if.exists() and b_if.read_text().strip() == "01":
                return f"/dev/{Path(hidraw).name}"
    raise RuntimeError(f"Raw HID interface (if01) not found for {vid_hex}:{pid_hex}")


class HidapiTransport:
    def __init__(self, vid: int, pid: int) -> None:
        try:
            import hid  # type: ignore
        except ImportError as exc:
            raise RuntimeError("hidapi missing: pip3 install hidapi") from exc
        devs = [d for d in hid.enumerate(vid, pid) if d.get("usage_page") == RAW_HID_USAGE_PAGE]
        if not devs:
            raise RuntimeError(f"Raw HID interface not found for {vid:04X}:{pid:04X}")
        self.dev = hid.device()
        self.dev.open_path(devs[0]["path"])
        time.sleep(0.05)
        self.drain()

    def drain(self) -> None:
        self.dev.set_nonblocking(1)
        while self.dev.read(64):
            pass
        self.dev.set_nonblocking(0)

    def read_one(self, cmd: int, timeout: float) -> bytes:
        r = bytes(self.dev.read(64, int(timeout * 1000)))
        if not r:
            raise TimeoutError(f"No HID response for cmd 0x{cmd:02X}")
        return r

    def xfer(self, payload: bytes, timeout: float = 1.0) -> bytes:
        self.drain()
        self.dev.write(b"\x00" + payload)
        r = self.read_one(payload[0], timeout)
        for _ in range(3):
            if payload[0] == 0xFE or r[0] == payload[0]:
                return r
            r = self.read_one(payload[0], timeout)
        return r

    def close(self) -> None:
        self.dev.close()


class HidrawTransport:
    def __init__(self, path: str) -> None:
        self.path = path
        self.fd = os.open(path, os.O_RDWR | os.O_NONBLOCK)

    def read_one(self, cmd: int, timeout: float) -> bytes:
        r, _, _ = select.select([self.fd], [], [], timeout)
        if not r:
            raise TimeoutError(f"No HID response from {self.path} for cmd 0x{cmd:02X}")
        return os.read(self.fd, 64)

    def xfer(self, payload: bytes, timeout: float = 1.0) -> bytes:
        while True:
            try:
                if not os.read(self.fd, 64):
                    break
            except BlockingIOError:
                break
        os.write(self.fd, b"\x00" + payload)
        r = self.read_one(payload[0], timeout)
        for _ in range(3):
            if payload[0] == 0xFE or r[0] == payload[0]:
                return r
            r = self.read_one(payload[0], timeout)
        return r

    def close(self) -> None:
        os.close(self.fd)


def check_echo(sent: list[int], reply: bytes, echo_len: int) -> bool:
    if len(reply) < echo_len or len(sent) < echo_len:
        return False
    return list(reply[:echo_len]) == list(sent[:echo_len])


def parse_via_protocol(reply: bytes) -> int:
    return (reply[1] << 8) | reply[2]


def parse_vial_id(reply: bytes) -> tuple[int, str]:
    proto = struct.unpack_from("<I", reply, 0)[0]
    uid = reply[4:12].hex()
    return proto, uid


def parse_u32_be(reply: bytes, offset: int = 2) -> int:
    return struct.unpack_from(">I", reply, offset)[0]


def probe_via(xfer_fn: Callable[[list[int]], bytes], target_proto: int, rows: int, cols: int) -> list[str]:
    errors: list[str] = []

    def send(pkt: list[int], echo_len: int) -> bytes:
        if pkt[0] in FORBIDDEN_CMDS:
            raise ValueError(f"Refusing non-readonly command 0x{pkt[0]:02X}")
        r = xfer_fn(pkt)
        if not check_echo(pkt, r, echo_len):
            errors.append(f"Echo mismatch for {[hex(x) for x in pkt[:echo_len]]}: got {[hex(x) for x in r[:echo_len]]}")
        return r

    r_proto = send([0x01], 1)
    proto = parse_via_protocol(r_proto)
    if target_proto == 9 and proto != 9:
        errors.append(f"VIA protocol expected 9, got {proto}")
    elif target_proto >= 11 and proto < 11:
        errors.append(f"VIA protocol expected >= 11 (target {target_proto}), got {proto}")

    r_layers = send([0x11], 1)
    layers = r_layers[1]
    if layers == 0:
        errors.append("Layer count is 0")

    send([0x02, 0x02], 2)  # layout options
    r_mc = send([0x0C], 1)  # macro count
    r_ms = send([0x0D], 1)  # macro buffer size
    _ = (r_mc[1], (r_ms[1] << 8) | r_ms[2])

    total_bytes = layers * rows * cols * 2
    for off in range(0, total_bytes, 28):
        sz = min(28, total_bytes - off)
        send([0x12, (off >> 8) & 0xFF, off & 0xFF, sz], 4)

    if target_proto >= 12:
        send([0x02, 0x03, 0x00], 3)  # matrix state with row offset 0
        if rows > 2:
            send([0x02, 0x03, 0x02], 3)  # matrix state with non-zero row offset
        send([0x02, 0x04], 2)        # firmware version
        r_kc = send([0x02, 0x06], 2)  # keycodes version
        kc_ver = parse_u32_be(r_kc, 2)
        if kc_ver not in (8, 9):
            errors.append(f"Keycodes version 0x{kc_ver:08X} outside 0x08..0x09")
    else:
        send([0x02, 0x03], 2)

    return errors


def probe_vial(xfer_fn: Callable[[list[int]], bytes]) -> list[str]:
    errors: list[str] = []

    def send(pkt: list[int]) -> bytes:
        if pkt[0] in FORBIDDEN_CMDS:
            raise ValueError(f"Refusing non-readonly command 0x{pkt[0]:02X}")
        return xfer_fn(pkt)

    r_proto = send([0x01])
    if not check_echo([0x01], r_proto, 1):
        errors.append("0x01 echo mismatch")
    if parse_via_protocol(r_proto) != 9:
        errors.append(f"Vial requires VIA protocol 9, got {parse_via_protocol(r_proto)}")

    r_id = send([0xFE, 0x00])
    vial_proto, _ = parse_vial_id(r_id)
    if vial_proto > 6:
        errors.append(f"Unexpected Vial protocol {vial_proto}")

    r_sz = send([0xFE, 0x01])
    sz = struct.unpack_from("<I", r_sz, 0)[0]
    if sz == 0 or sz > 16384:
        errors.append(f"Suspicious Vial def size {sz}")
    for blk in range((sz + 31) // 32):
        send([0xFE, 0x02] + list(struct.pack("<I", blk)))

    cur = 0
    for _ in range(8):
        r_q = send([0xFE, 0x09, cur & 0xFF, (cur >> 8) & 0xFF])
        words = struct.unpack_from("<16H", r_q, 0)
        if 0xFFFF in words:
            break
        nxt = max(words)
        if nxt <= cur:
            errors.append("0xFE 0x09 QMK settings query loop did not advance or terminate with 0xFFFF")
            break
        cur = nxt
    else:
        errors.append("0xFE 0x09 QMK settings query exceeded 8 iterations")

    send([0xFE, 0x0D, 0x00])
    return errors


def main() -> int:
    p = argparse.ArgumentParser(description="Read-only VIA/Vial HID probe")
    p.add_argument("--board", choices=tuple(BOARDS.keys()), required=True)
    p.add_argument("--dev", help="Explicit /dev/hidrawX path")
    g = p.add_mutually_exclusive_group(required=True)
    g.add_argument("--via", type=int, choices=(9, 13), help="Probe VIA startup sequence")
    g.add_argument("--vial", action="store_true", help="Probe Vial startup sequence")
    args = p.parse_args()

    cfg = BOARDS[args.board]
    if args.dev:
        tr = HidrawTransport(args.dev)
    elif sys.platform.startswith("linux"):
        try:
            tr = HidrawTransport(find_raw_hid(cfg["vid"], cfg["pid"]))
        except RuntimeError:
            tr = HidapiTransport(cfg["vid"], cfg["pid"])
    else:
        tr = HidapiTransport(cfg["vid"], cfg["pid"])

    def xfer(pkt: list[int]) -> bytes:
        payload = bytes(pkt) + b"\x00" * (32 - len(pkt))
        return tr.xfer(payload)

    try:
        if args.vial:
            errs = probe_vial(xfer)
        else:
            errs = probe_via(xfer, args.via, cfg["rows"], cfg["cols"])
    finally:
        tr.close()

    if errs:
        for e in errs:
            print(f"FAIL: {e}")
        return 1
    print(f"PASS: {args.board} ({'vial' if args.vial else f'via {args.via}'})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
