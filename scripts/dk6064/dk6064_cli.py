#!/usr/bin/env python3
"""Host CLI for DK6064 VIA/Vial & custom ultra-low-power firmware.

Transports:
  * Linux  : /dev/hidrawX (no extra package; needs udev rule, see docs/dk6064/flashing.md)
  * macOS  : hidapi  (`pip3 install hidapi`)
  * other  : hidapi fallback
"""

from __future__ import annotations

import argparse
import errno
import glob
import json
import lzma
import os
import select
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

DK6064_VID = "45d4"
DK6064_PID = "0111"

PWR_STATES = {
    0: "USB_ACTIVE",
    1: "BLE_ACTIVE",
    2: "BLE_LIGHT_STOP",
    3: "BLE_DEEP_SLEEP",
    4: "SOFT_LOCK",
}

OVERRIDES = {
    0: "AUTO",
    1: "FORCE_USB",
    2: "FORCE_BLE",
}


def find_raw_hid() -> str:
    by_id = sorted(glob.glob("/dev/input/by-id/*DK6064*if01-hidraw"))
    if by_id:
        return os.path.realpath(by_id[0])

    for hidraw in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        uevent = Path(hidraw, "device/uevent")
        if not uevent.exists():
            continue
        text = uevent.read_text(errors="ignore")
        if DK6064_VID.upper() in text.upper() and DK6064_PID.upper() in text.upper():
            # Pick interface 1 (VIA/Vial Raw HID) via parent USB interface number
            b_if = Path(hidraw, "device/../bInterfaceNumber")
            if b_if.exists() and b_if.read_text().strip() == "01":
                return f"/dev/{Path(hidraw).name}"
    raise RuntimeError("DK6064 VIA/Vial Raw HID interface (if01) not found")


RAW_HID_USAGE_PAGE = 0xFF60  # VIA/Vial Raw HID interface (if01)


class HidapiTransport:
    """Raw HID via hidapi (macOS / Windows / Linux fallback)."""

    def __init__(self) -> None:
        try:
            import hid  # type: ignore
        except ImportError as exc:
            raise RuntimeError("hidapi missing: pip3 install hidapi") from exc
        devs = [d for d in hid.enumerate(int(DK6064_VID, 16), int(DK6064_PID, 16))
                if d.get("usage_page") == RAW_HID_USAGE_PAGE]
        if not devs:
            raise RuntimeError("DK6064 VIA/Vial Raw HID interface not found "
                               "(macOS: accept 'Allow accessory to connect' first)")
        self.dev = hid.device()
        self.dev.open_path(devs[0]["path"])
        time.sleep(0.05)  # macOS delivers a stale report shortly after open
        self.drain()

    def drain(self) -> None:
        # macOS can deliver a stale zero report right after open; drop anything queued
        self.dev.set_nonblocking(1)
        while self.dev.read(64):
            pass
        self.dev.set_nonblocking(0)

    def xfer(self, payload: bytes, timeout: float) -> bytes:
        self.drain()
        self.dev.write(b"\x00" + payload)
        return self.read(payload[0], timeout)

    def read(self, cmd: int, timeout: float) -> bytes:
        r = bytes(self.dev.read(64, int(timeout * 1000)))
        if not r:
            raise TimeoutError(f"No HID response for cmd 0x{cmd:02X}")
        return r

    def close(self) -> None:
        self.dev.close()


class HidrawTransport:
    """Linux /dev/hidrawX."""

    def __init__(self, path: str) -> None:
        self.path = path
        self.fd = os.open(path, os.O_RDWR | os.O_NONBLOCK)

    def xfer(self, payload: bytes, timeout: float) -> bytes:
        while True:  # drop stale reports
            try:
                if not os.read(self.fd, 64):
                    break
            except BlockingIOError:
                break
        os.write(self.fd, b"\x00" + payload)
        return self.read(payload[0], timeout)

    def read(self, cmd: int, timeout: float) -> bytes:
        r, _, _ = select.select([self.fd], [], [], timeout)
        if not r:
            raise TimeoutError(f"No HID response from {self.path} for cmd 0x{cmd:02X}")
        return os.read(self.fd, 64)

    def close(self) -> None:
        os.close(self.fd)


_TRANSPORT = None


def open_transport(dev: str | None):
    """One handle per CLI run (re-opening per command re-triggers stale reports on macOS)."""
    global _TRANSPORT
    if _TRANSPORT is None:
        if dev:
            _TRANSPORT = HidrawTransport(dev)
        elif sys.platform.startswith("linux"):
            try:
                _TRANSPORT = HidrawTransport(find_raw_hid())
            except RuntimeError:
                _TRANSPORT = HidapiTransport()
        else:
            _TRANSPORT = HidapiTransport()
    return _TRANSPORT


def close_transport() -> None:
    global _TRANSPORT
    if _TRANSPORT is not None:
        _TRANSPORT.close()
        _TRANSPORT = None


def hid_xfer(pkt: list[int], dev: str | None = None, timeout: float = 1.0) -> bytes:
    payload = bytes(pkt) + b"\x00" * (32 - len(pkt))
    t = open_transport(dev)
    r = t.xfer(payload, timeout)
    # VIA/vendor replies echo the command byte (Vial 0xFE replies carry raw data instead):
    # skip late/stale reports until the matching reply arrives
    for _ in range(3):
        if pkt[0] == 0xFE or r[0] == pkt[0]:
            return r
        r = t.read(pkt[0], timeout)
    raise RuntimeError(f"Unexpected reply {r[:4].hex()} for cmd 0x{pkt[0]:02X}")


def cmd_info(args: argparse.Namespace) -> None:
    proto = hid_xfer([0x01], args.dev)
    vial_id = hid_xfer([0xFE, 0x00], args.dev)
    vial_sz = hid_xfer([0xFE, 0x01], args.dev)
    layers = hid_xfer([0x11], args.dev)
    ver = hid_xfer([0xFD, 0x10], args.dev)
    sz = struct.unpack_from("<I", vial_sz, 0)[0]
    raw = bytearray()
    for blk in range((sz + 31) // 32):
        raw.extend(hid_xfer([0xFE, 0x02] + list(struct.pack("<I", blk)), args.dev)[:32])
    vial_json = lzma.decompress(bytes(raw[:sz])).decode("utf-8")
    if ver[0] == 0xFD and ver[1] == 0x10 and ver[2] == 0x00 and ver[14:17] == b"cfw":
        ma, mi, pa, nv_v, vp, hm = ver[3], ver[4], ver[5], ver[6], ver[7], ver[8]
        gh = struct.unpack_from(">I", ver, 9)[0]
        dirty = "dirty" if ver[13] else "clean"
        mode = "via" if hm else "vial"
        print(f"Firmware     : {ma}.{mi}.{pa}_cfw ({gh:08x}, {dirty}, nv v{nv_v}, vial v{vp}, host {mode})")
    else:
        print("Firmware     : stock or older custom build")
    print(f"VIA protocol : 0x{proto[1]:02x}{proto[2]:02x}")
    print(f"Vial proto   : {struct.unpack_from('<I', vial_id, 0)[0]}")
    print(f"Vial UID     : {vial_id[4:12].hex()}")
    print(f"Layers       : {layers[1]}")
    print(f"Vial def XZ  : {sz} bytes (decompressed {len(vial_json)} bytes)")


def cmd_telemetry(args: argparse.Namespace) -> None:
    r = hid_xfer([0xFD, 0x01], args.dev)
    if r[0] != 0xFD or r[1] != 0x01:
        raise RuntimeError(f"Unexpected response (stock firmware?): {r[:8].hex()}")
    (
        ver, state, vbus, active_usb, ovr, wk, sysclk, led_flags,
        light_ms, deep_sec, wake_ms, stops, deeps, ble_tx, rx_tot, slots, last_wake
    ) = struct.unpack_from("<BBBBBBBBHHHIIIHBB", r, 2)
    print(f"Schema       : v{ver}")
    print(f"Power state  : {PWR_STATES.get(state, state)}")
    print(f"USB VBUS PC14: {vbus}")
    print(f"Active mode  : {'USB' if active_usb else 'BLE'}")
    print(f"Override     : {OVERRIDES.get(ovr, ovr)}")
    print(f"WK_PIN PA15  : {wk}")
    print(f"SYSCLK       : {sysclk} MHz")
    print(f"LED flags    : 0x{led_flags:02X}")
    print(f"Light STOP   : {light_ms} ms")
    print(f"Deep sleep   : {deep_sec} s")
    print(f"BLE wake dly : {wake_ms} ms")
    print(f"STOP count   : {stops} (deep={deeps}, last_wake=0x{last_wake:02X})")
    print(f"BLE TX/RX    : tx_frames={ble_tx}, rx_bytes={rx_tot}")
    print(f"NV slots used: {slots}")

    r_rx = hid_xfer([0xFD, 0x06], args.dev)
    cnt = r_rx[2]
    spurious_wakes, soft_locks = struct.unpack_from("<II", r_rx, 24)
    print(f"Soft-Locks   : {soft_locks} (spurious_wakes={spurious_wakes})")
    print(f"Last UART RX : ({cnt} B) {r_rx[3:3+cnt].hex(' ')}")


def cmd_mode(args: argparse.Namespace) -> None:
    m = {"auto": 0, "usb": 1, "ble": 2}[args.mode]
    r = hid_xfer([0xFD, 0x02, m], args.dev)
    print(f"Mode override -> {args.mode} (resp={r[:4].hex()})")


def cmd_host(args: argparse.Namespace) -> None:
    m = {"vial": 0, "via": 1}[args.host_mode]
    r = hid_xfer([0xFD, 0x11, m], args.dev)
    print(f"Host mode -> {args.host_mode} (resp={r[:4].hex()})")


def cmd_set_power(args: argparse.Namespace) -> None:
    pkt = [0xFD, 0x03] + list(struct.pack("<HHHB", args.light_ms, args.deep_sec, args.wake_ms, args.led_flags))
    r = hid_xfer(pkt, args.dev)
    print(f"Power config saved (resp={r[:10].hex()})")


def cmd_ble_cmd(args: argparse.Namespace) -> None:
    cmds = {"unpair": 0x04, "ch1": 0x07, "ch2": 0x08, "ch3": 0x09, "24g": 0x0A}
    c = cmds[args.action]
    r = hid_xfer([0xFD, 0x04, c], args.dev)
    print(f"Sent BLE action {args.action} (0x{c:02X}) resp={r[:4].hex()}")


def cmd_test_key(args: argparse.Namespace) -> None:
    kc = int(args.keycode, 0)
    mods = int(args.mods, 0)
    r = hid_xfer([0xFD, 0x05, mods & 0xFF, kc & 0xFF], args.dev)
    print(f"Injected keycode=0x{kc:02X} mods=0x{mods:02X} resp={r[:5].hex()}")


def cmd_lock(args: argparse.Namespace) -> None:
    r = hid_xfer([0xFD, 0x07, 0x01], args.dev)
    print(f"Soft-Lock requested (resp={r[:4].hex()})")


def cmd_unlock(args: argparse.Namespace) -> None:
    r = hid_xfer([0xFD, 0x07, 0x00], args.dev)
    print(f"Soft-Unlock requested (resp={r[:4].hex()})")


def cmd_bootloader(args: argparse.Namespace) -> None:
    cmd = [0xFD, 0xB0] if args.vendor else [0x0B]
    r = hid_xfer(cmd, args.dev)
    print(f"Bootloader jump requested (cmd=0x{cmd[0]:02X}, resp={r[:4].hex()})")


def _has_info_uf2(mnt: Path) -> bool:
    return (mnt / "INFO_UF2.TXT").is_file() or (mnt / "info_uf2.txt").is_file()


def _iter_lsblk_nodes(nodes: list[dict], parent_tran: str | None = None):
    for node in nodes:
        tran = node.get("tran") or parent_tran
        yield node, tran
        if node.get("children"):
            yield from _iter_lsblk_nodes(node["children"], tran)


def find_uf2_mount() -> Path | None:
    if sys.platform == "darwin":
        for vol in sorted(Path("/Volumes").glob("*")):
            if _has_info_uf2(vol):
                return vol
        return None
    out = subprocess.check_output(
        ["lsblk", "-J", "-o", "NAME,PATH,LABEL,MODEL,MOUNTPOINT,TRAN"], text=True
    )
    data = json.loads(out)
    nodes = list(_iter_lsblk_nodes(data.get("blockdevices", [])))

    # 1. Check already-mounted devices first
    for node, tran in nodes:
        mp = node.get("mountpoint")
        label = (node.get("label") or "").upper()
        model = (node.get("model") or "").upper()
        if not mp:
            continue
        p = Path(mp)
        if _has_info_uf2(p):
            return p
        if tran == "usb" and ("UF2" in model or any(k in label for k in ("UF2", "DK6064", "BOOT", "STM", "BLADEFLY"))):
            if _has_info_uf2(p):
                return p

    # 2. Try mounting unmounted USB block devices via udisksctl and verify INFO_UF2.TXT
    for node, tran in nodes:
        if tran != "usb" or node.get("mountpoint"):
            continue
        dev_path = node.get("path")
        label = (node.get("label") or "").upper()
        model = (node.get("model") or "").upper()
        if not dev_path:
            continue
        # Only try leaf partitions or unpartitioned USB disks
        if node.get("children"):
            continue
        if label and "UF2" not in model and not any(k in label for k in ("UF2", "DK6064", "BOOT", "STM", "BLADEFLY")):
            continue
        res = subprocess.run(
            ["udisksctl", "mount", "-b", dev_path, "--no-user-interaction"],
            capture_output=True,
            text=True,
        )
        if res.returncode != 0:
            print(f"udisksctl mount {dev_path} failed: {res.stderr.strip()}")
            continue
        # Re-read lsblk to find actual mountpoint
        out2 = subprocess.check_output(
            ["lsblk", "-J", "-o", "PATH,MOUNTPOINT", dev_path], text=True
        )
        for dev in json.loads(out2).get("blockdevices", []):
            mp2 = dev.get("mountpoint")
            if mp2 and _has_info_uf2(Path(mp2)):
                return Path(mp2)
    return None


def cmd_flash(args: argparse.Namespace) -> None:
    uf2 = Path(args.uf2)
    if not uf2.exists():
        raise FileNotFoundError(uf2)
    mnt = find_uf2_mount()
    if mnt is None:
        print("TinyUF2 not mounted yet; sending bootloader jump (0x0B)...")
        try:
            hid_xfer([0x0B], args.dev)
            close_transport()
        except Exception as exc:
            print(f"Bootloader jump hint failed ({exc}); put board into TinyUF2 manually.")
        for _ in range(20):
            time.sleep(0.5)
            mnt = find_uf2_mount()
            if mnt is not None:
                break
    if mnt is None:
        raise RuntimeError("TinyUF2 mass-storage drive not found")
    dst = mnt / uf2.name
    try:
        shutil.copyfile(uf2, dst)
        os.sync()
    except OSError as exc:
        # TinyUF2 resets right after the last block; the volume vanishes before the host finishes (normal on macOS)
        if exc.errno not in (errno.EIO, errno.ENXIO, errno.ENOENT, errno.ENODEV):
            raise
        print(f"Copy ended with '{exc.strerror}' (expected: bootloader reset after last block)")
    for _ in range(30):
        time.sleep(0.5)
        if find_uf2_mount() is None:
            break
    print(f"Flashed {uf2} -> {mnt} (bootloader rebooted into firmware)")


def main() -> int:
    p = argparse.ArgumentParser(description="DK6064 Custom Firmware CLI")
    p.add_argument("--dev", help="Explicit /dev/hidrawX path (Linux); default: auto (hidraw on Linux, hidapi elsewhere)")
    sub = p.add_subparsers(dest="cmd", required=True)

    sub.add_parser("info").set_defaults(fn=cmd_info)
    sub.add_parser("telemetry").set_defaults(fn=cmd_telemetry)

    pm = sub.add_parser("mode")
    pm.add_argument("mode", choices=["auto", "usb", "ble"])
    pm.set_defaults(fn=cmd_mode)

    ph = sub.add_parser("host")
    ph.add_argument("host_mode", choices=["vial", "via"])
    ph.set_defaults(fn=cmd_host)

    pp = sub.add_parser("set-power")
    pp.add_argument("--light-ms", type=int, default=50)
    pp.add_argument("--deep-sec", type=int, default=300)
    pp.add_argument("--wake-ms", type=int, default=20)
    pp.add_argument("--led-flags", type=lambda x: int(x, 0), default=0x07)
    pp.set_defaults(fn=cmd_set_power)

    pb = sub.add_parser("ble-cmd")
    pb.add_argument("action", choices=["unpair", "ch1", "ch2", "ch3", "24g"])
    pb.set_defaults(fn=cmd_ble_cmd)

    pk = sub.add_parser("test-key")
    pk.add_argument("keycode", help="HID keycode (e.g. 0x04 for A)")
    pk.add_argument("--mods", default="0x00")
    pk.set_defaults(fn=cmd_test_key)

    sub.add_parser("lock").set_defaults(fn=cmd_lock)
    sub.add_parser("unlock").set_defaults(fn=cmd_unlock)

    pbl = sub.add_parser("bootloader")
    pbl.add_argument("--vendor", action="store_true", help="Use 0xFD 0xB0 instead of VIA 0x0B")
    pbl.set_defaults(fn=cmd_bootloader)

    pf = sub.add_parser("flash")
    pf.add_argument("uf2", help="Path to .uf2 file")
    pf.set_defaults(fn=cmd_flash)

    args = p.parse_args()
    try:
        args.fn(args)
    finally:
        close_transport()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
