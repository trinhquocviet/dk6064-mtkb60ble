#!/usr/bin/env python3
"""Host CLI for MTKB60BLE VIA/Vial & custom ultra-low-power firmware.

Transports:
  * Linux  : /dev/hidrawX (or hidapi fallback)
  * macOS  : hidapi (`pip3 install hidapi`)
"""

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

MTKB_VID = "1915"
MTKB_PID = "520b"
PLUM_FAMILY_ID = 0xABCDF401
PLUM_MIN_ADDR = 0x08010000
PLUM_MAX_ADDR = 0x08040000
UF2_MAGIC0 = 0x0A324655
UF2_MAGIC1 = 0x9E5D5157
UF2_MAGIC2 = 0x0AB16F30
RAW_HID_USAGE_PAGE = 0xFF60
SAVE_TIMEOUT_SEC = 2.0  # Covers ~0.8 s Sector 3 x8 XIP flash erase stall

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
    by_id = sorted(glob.glob("/dev/input/by-id/*MTKB*if01-hidraw"))
    if by_id:
        return os.path.realpath(by_id[0])

    for hidraw in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        uevent = Path(hidraw, "device/uevent")
        if not uevent.exists():
            continue
        text = uevent.read_text(errors="ignore")
        if MTKB_VID.upper() in text.upper() and MTKB_PID.upper() in text.upper():
            b_if = Path(hidraw, "device/../bInterfaceNumber")
            if b_if.exists() and b_if.read_text().strip() == "01":
                return f"/dev/{Path(hidraw).name}"
    raise RuntimeError("MTKB60BLE VIA/Vial Raw HID interface (if01) not found")


class HidapiTransport:
    """Raw HID via hidapi (macOS / Windows / Linux fallback)."""

    def __init__(self) -> None:
        try:
            import hid  # type: ignore
        except ImportError as exc:
            raise RuntimeError("hidapi missing: pip3 install hidapi") from exc
        devs = [
            d
            for d in hid.enumerate(int(MTKB_VID, 16), int(MTKB_PID, 16))
            if d.get("usage_page") == RAW_HID_USAGE_PAGE
        ]
        if not devs:
            raise RuntimeError(
                "MTKB60BLE VIA/Vial Raw HID interface not found "
                "(macOS: accept 'Allow accessory to connect' first)"
            )
        self.dev = hid.device()
        self.dev.open_path(devs[0]["path"])
        time.sleep(0.05)
        self.drain()

    def drain(self) -> None:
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
        while True:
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


def _decode_battery(r: bytes) -> tuple[int, int, int, int, int, int, int]:
    if r[0] != 0xFD or r[1] != 0x08 or r[2] != 0x00:
        raise RuntimeError(f"Battery query failed: {r[:17].hex()}")
    return struct.unpack_from("<BHHHHIB", r, 3)


def cmd_battery(args: argparse.Namespace) -> None:
    fresh = 0 if getattr(args, "cached", False) else {"none": 1, "pu": 2, "pd": 3}[getattr(args, "probe", "none")]
    r = hid_xfer([0xFD, 0x08, fresh], args.dev)
    pct, raw_adc, vbat_mv, vdda_mv, vref_raw, count, last_ble_tx = _decode_battery(r)
    level = {100: "OK", 15: "LOW", 5: "CRITICAL"}.get(pct, f"{pct}%")
    print(f"Battery      : {level} (BLE level {pct}%; coarse, from VDDA LDO dropout — PB0 has no divider)")
    print(f"VDDA est     : {vdda_mv} mV (VREFINT raw={vref_raw}; < 3250 mV = LOW, < 3100 mV = CRITICAL)")
    print(f"Sample count : {count} (last BLE FD 0D tx={last_ble_tx}%)")


def cmd_led_test(args: argparse.Namespace) -> None:
    mask = {"off": 0, "pc11": 1, "pa8": 2, "pb8": 4, "all": 7}[args.led]
    r = hid_xfer([0xFD, 0x0A, mask, args.seconds], args.dev)
    if r[2] != 0x00:
        raise RuntimeError(f"LED_TEST unsupported: {r[:4].hex()}")
    print(f"LED test: {args.led} (mask=0x{mask:02X}) for {args.seconds} s")


def cmd_adc_probe(args: argparse.Namespace) -> None:
    for pull, pname in ((0, "analog"), (1, "pull-up"), (2, "pull-down")):
        for smp in (0, 4, 7):
            r = hid_xfer([0xFD, 0x0C, smp, pull], args.dev)
            if r[2] != 0x00:
                raise RuntimeError(f"ADC_PROBE unsupported: {r[:4].hex()}")
            mn, mx, avg = struct.unpack_from("<HHH", r, 3)
            print(f"PB0 {pname:9s} smp={smp}: min={mn:4d} max={mx:4d} avg={avg:4d} (~{avg * 3300 // 4095} mV)")


def cmd_fault(args: argparse.Namespace) -> None:
    r = hid_xfer([0xFD, 0x09], args.dev)
    if r[2] != 0x00:
        raise RuntimeError(f"GET_FAULT unsupported: {r[:4].hex()}")
    bkp1, ipsr, pc, total = struct.unpack_from("<IIII", r, 3)
    magic_ok = (bkp1 & 0xFFFF0000) == 0xFA170000
    names = {2: "NMI", 3: "HardFault", 4: "MemManage", 5: "BusFault", 6: "UsageFault",
             11: "SVCall", 12: "DebugMon", 14: "PendSV", 15: "SysTick"}
    exc = ipsr & 0x1FF
    name = names.get(exc, f"IRQ{exc - 16}" if exc >= 16 else f"exc{exc}")
    print(f"Fault guard  : {'valid' if magic_ok else 'no record'} (BKP1R=0x{bkp1:08X}, consecutive={bkp1 & 0xFF if magic_ok else 0})")
    print(f"Last fault   : IPSR={exc} ({name}), PC=0x{pc:08X}")
    print(f"Total faults : {total}")


def cmd_status(args: argparse.Namespace) -> None:
    r = hid_xfer([0xFD, 0x01], args.dev)
    if r[0] != 0xFD or r[1] != 0x01:
        raise RuntimeError(f"Unexpected response (stock firmware?): {r[:8].hex()}")
    r_up = hid_xfer([0x02, 0x01], args.dev)
    uptime_ms = struct.unpack_from(">I", r_up, 2)[0]
    (
        ver, state, vbus, active_usb, ovr, wk, sysclk, led_flags,
        light_ms, deep_sec, wake_ms, stops, deeps, ble_tx, rx_tot, slots, last_wake,
    ) = struct.unpack_from("<BBBBBBBBHHHIIIHBB", r, 2)
    print(f"Schema       : v{ver}")
    print(f"Uptime       : {uptime_ms} ms")
    print(f"Power state  : {PWR_STATES.get(state, state)}")
    print(f"USB VBUS PC10: {vbus}")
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

    r_bat = hid_xfer([0xFD, 0x08, 0x00], args.dev)
    pct, raw_adc, vbat_mv, vdda_mv, vref_raw, cnt_bat, last_ble = _decode_battery(r_bat)
    print(f"Battery      : {pct}% ({vbat_mv} mV, raw={raw_adc}, vdda={vdda_mv} mV, vref={vref_raw}, n={cnt_bat}, ble_tx={last_ble}%)")

    r_rx = hid_xfer([0xFD, 0x06], args.dev)
    cnt = r_rx[2]
    spurious_wakes, soft_locks = struct.unpack_from("<II", r_rx, 24)
    print(f"Soft-Locks   : {soft_locks} (spurious_wakes={spurious_wakes})")
    print(f"Last UART RX : ({cnt} B) {r_rx[3:3 + cnt].hex(' ')}")


def cmd_diag(args: argparse.Namespace) -> None:
    proto = hid_xfer([0x01], args.dev)
    via_proto = (proto[1] << 8) | proto[2]
    r_rx = hid_xfer([0xFD, 0x06], args.dev)
    r_mat = hid_xfer([0x02, 0x03, 0x00] if via_proto >= 12 else [0x02, 0x03], args.dev)
    cnt = r_rx[2]
    rx_tot, spurious_wakes, soft_locks = struct.unpack_from("<III", r_rx, 20)
    rows = struct.unpack_from(">5H", r_mat, 3 if via_proto >= 12 else 2)
    print(f"UART RX tot  : {rx_tot}")
    print(f"Soft-Locks   : {soft_locks} (spurious_wakes={spurious_wakes})")
    print(f"Last UART RX : ({cnt} B) {r_rx[3:3 + cnt].hex(' ')}")
    print("Live matrix  : " + " ".join(f"r{i}=0x{m:04X}" for i, m in enumerate(rows)))


def cmd_mode(args: argparse.Namespace) -> None:
    m = {"auto": 0, "usb": 1, "ble": 2}[args.mode]
    r = hid_xfer([0xFD, 0x02, m], args.dev, timeout=1.5)
    print(f"Mode override -> {args.mode} (resp={r[:4].hex()})")


def cmd_host(args: argparse.Namespace) -> None:
    m = {"vial": 0, "via": 1}[args.host_mode]
    r = hid_xfer([0xFD, 0x11, m], args.dev, timeout=SAVE_TIMEOUT_SEC)
    if r[2] != 0x00:
        raise RuntimeError(f"Host mode switch rejected: {r[:4].hex()}")
    print(f"Host mode -> {args.host_mode} (resp={r[:4].hex()})")


def cmd_set_power(args: argparse.Namespace) -> None:
    pkt = [0xFD, 0x03] + list(struct.pack("<HHHB", args.light_ms, args.deep_sec, args.wake_ms, args.led_flags))
    r = hid_xfer(pkt, args.dev, timeout=SAVE_TIMEOUT_SEC)
    print(f"Power config saved (resp={r[:10].hex()})")


def cmd_ble_cmd(args: argparse.Namespace) -> None:
    # 0x0E (RADIO_DFU) is strictly forbidden on nRF51822
    cmds = {"unpair": 0x04, "ch1": 0x07, "ch2": 0x08, "ch3": 0x09, "24g": 0x0A}
    c = cmds[args.action]
    r = hid_xfer([0xFD, 0x04, c], args.dev)
    if r[2] != 0x00:
        raise RuntimeError(f"BLE action rejected by firmware: {r[:4].hex()}")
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
    print(f"PlumBootloader jump requested (cmd=0x{cmd[0]:02X}, resp={r[:4].hex()})")


def _has_plum_uf2(mnt: Path) -> bool:
    return (mnt / "PLUM_UF2.TXT").is_file() or (mnt / "plum_uf2.txt").is_file()


def _iter_lsblk_nodes(nodes: list[dict], parent_tran: str | None = None):
    for node in nodes:
        tran = node.get("tran") or parent_tran
        yield node, tran
        if node.get("children"):
            yield from _iter_lsblk_nodes(node["children"], tran)


def find_uf2_mount() -> Path | None:
    if sys.platform == "darwin":
        for vol in sorted(Path("/Volumes").glob("*")):
            if _has_plum_uf2(vol):
                return vol
        return None
    out = subprocess.check_output(
        ["lsblk", "-J", "-o", "NAME,PATH,LABEL,MODEL,MOUNTPOINT,TRAN"], text=True
    )
    data = json.loads(out)
    nodes = list(_iter_lsblk_nodes(data.get("blockdevices", [])))

    for node, _tran in nodes:
        mp = node.get("mountpoint")
        if mp and _has_plum_uf2(Path(mp)):
            return Path(mp)

    for node, tran in nodes:
        if tran != "usb" or node.get("mountpoint") or node.get("children"):
            continue
        dev_path = node.get("path")
        label = (node.get("label") or "").upper()
        model = (node.get("model") or "").upper()
        if not dev_path:
            continue
        if label and "PLUM" not in label and "UF2" not in model and "STM" not in label:
            continue
        res = subprocess.run(
            ["udisksctl", "mount", "-b", dev_path, "--no-user-interaction"],
            capture_output=True,
            text=True,
        )
        if res.returncode != 0:
            continue
        out2 = subprocess.check_output(
            ["lsblk", "-J", "-o", "PATH,MOUNTPOINT", dev_path], text=True
        )
        for dev in json.loads(out2).get("blockdevices", []):
            mp2 = dev.get("mountpoint")
            if mp2 and _has_plum_uf2(Path(mp2)):
                return Path(mp2)
    return None


def validate_plum_uf2(uf2: Path) -> int:
    data = uf2.read_bytes()
    if len(data) == 0 or len(data) % 512 != 0:
        raise ValueError(f"Invalid UF2 size {len(data)} (expected non-empty multiple of 512)")
    nblocks = len(data) // 512
    for i in range(nblocks):
        blk = data[i * 512 : (i + 1) * 512]
        m0, m1, _flags, addr, psiz, bno, tot, fam = struct.unpack_from("<IIIIIIII", blk, 0)
        m2 = struct.unpack_from("<I", blk, 508)[0]
        if m0 != UF2_MAGIC0 or m1 != UF2_MAGIC1 or m2 != UF2_MAGIC2:
            raise ValueError(f"Block {i}: invalid UF2 magic")
        if fam != PLUM_FAMILY_ID:
            raise ValueError(f"Block {i}: familyID 0x{fam:08X} != 0x{PLUM_FAMILY_ID:08X}")
        if addr < PLUM_MIN_ADDR or (addr + psiz) > PLUM_MAX_ADDR:
            raise ValueError(
                f"Block {i}: targetAddr 0x{addr:08X}..0x{addr + psiz:08X} outside 0x08010000..0x0803FFFF"
            )
        if bno != i or tot != nblocks:
            raise ValueError(f"Block {i}: sequence {bno}/{tot} mismatch")
    return nblocks


def cmd_flash(args: argparse.Namespace) -> None:
    uf2 = Path(args.uf2)
    if not uf2.exists():
        raise FileNotFoundError(uf2)
    nblocks = validate_plum_uf2(uf2)
    print(f"Verified UF2 {uf2.name}: {nblocks} blocks, family=0x{PLUM_FAMILY_ID:08X}, >= 0x{PLUM_MIN_ADDR:08X}")

    mnt = find_uf2_mount()
    if mnt is None:
        print("PlumBootloader not mounted yet; sending bootloader jump (0x0B)...")
        try:
            hid_xfer([0x0B], args.dev)
            close_transport()
        except Exception as exc:
            print(f"Bootloader jump hint failed ({exc}); hold ESC on USB plug-in if needed.")
        for _ in range(30):
            time.sleep(0.5)
            mnt = find_uf2_mount()
            if mnt is not None:
                break
    if mnt is None:
        raise RuntimeError("PlumBootloader mass-storage drive (PLUM_UF2.TXT) not found")
    dst = mnt / uf2.name
    try:
        shutil.copyfile(uf2, dst)
        os.sync()
    except OSError as exc:
        if exc.errno not in (errno.EIO, errno.ENXIO, errno.ENOENT, errno.ENODEV):
            raise
        print(f"Copy ended with '{exc.strerror}' (expected: PlumBootloader resets after last block)")
    for _ in range(30):
        time.sleep(0.5)
        if find_uf2_mount() is None:
            break
    print(f"Flashed {uf2} -> {mnt} (PlumBootloader rebooted into application)")


def main() -> int:
    p = argparse.ArgumentParser(description="MTKB60BLE Custom Firmware CLI")
    p.add_argument("--dev", help="Explicit /dev/hidrawX path (Linux); default: auto")
    sub = p.add_subparsers(dest="cmd", required=True)

    sub.add_parser("info").set_defaults(fn=cmd_info)
    sub.add_parser("status", aliases=["telemetry"]).set_defaults(fn=cmd_status)

    sub.add_parser("fault").set_defaults(fn=cmd_fault)
    pled = sub.add_parser("led-test")
    pled.add_argument("led", choices=["off", "pc11", "pa8", "pb8", "all"])
    pled.add_argument("--seconds", type=int, default=5)
    pled.set_defaults(fn=cmd_led_test)
    sub.add_parser("adc-probe").set_defaults(fn=cmd_adc_probe)
    pbat = sub.add_parser("battery")
    pbat.add_argument("--probe", choices=["none", "pu", "pd"], default="none",
                      help="Diagnostic: sample PB0 with internal pull-up/pull-down (floating-pin test)")
    pbat.add_argument("--cached", action="store_true", help="Read latest cached battery sample without triggering ADC burst")
    pbat.set_defaults(fn=cmd_battery)

    pm = sub.add_parser("mode")
    pm.add_argument("mode", choices=["auto", "usb", "ble"])
    pm.set_defaults(fn=cmd_mode)

    ph = sub.add_parser("host")
    ph.add_argument("host_mode", choices=["vial", "via"])
    ph.set_defaults(fn=cmd_host)

    pp = sub.add_parser("power", aliases=["set-power"])
    pp.add_argument("--light-ms", type=int, default=50)
    pp.add_argument("--deep-sec", type=int, default=300)
    pp.add_argument("--wake-ms", type=int, default=20)
    pp.add_argument("--led-flags", type=lambda x: int(x, 0), default=0x07)
    pp.set_defaults(fn=cmd_set_power)

    pb = sub.add_parser("ble", aliases=["ble-cmd"])
    pb.add_argument("action", choices=["unpair", "ch1", "ch2", "ch3", "24g"])
    pb.set_defaults(fn=cmd_ble_cmd)

    pk = sub.add_parser("key", aliases=["test-key"])
    pk.add_argument("keycode", help="HID keycode (e.g. 0x04 for A)")
    pk.add_argument("--mods", default="0x00")
    pk.set_defaults(fn=cmd_test_key)

    sub.add_parser("lock").set_defaults(fn=cmd_lock)
    sub.add_parser("unlock").set_defaults(fn=cmd_unlock)
    sub.add_parser("diag").set_defaults(fn=cmd_diag)

    pbl = sub.add_parser("boot", aliases=["bootloader"])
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
