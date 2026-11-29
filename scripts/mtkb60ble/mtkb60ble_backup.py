#!/usr/bin/env python3
"""Read-only Vial/EEPROM backup and bootloader probe for MTKB60BLE (0x1915:0x520B).

Saves all readable configuration and flash data before any modification is
attempted. By default this script runs strictly read-only HID queries. Pass
--probe-bootloader only AFTER verifying the backup manifest succeeds.
"""

import argparse
import glob
import hashlib
import json
import lzma
import os
import select
import shutil
import struct
import subprocess
import time
from pathlib import Path

MTKB_VID = 0x1915
MTKB_PID = 0x520B
RAW_HID_USAGE_PAGE = 0xFF60
RAW_HID_USAGE = 0x0061


class HidapiRaw:
    def __init__(self, vid: int, pid: int) -> None:
        import hid  # type: ignore

        devs = [
            d for d in hid.enumerate(vid, pid)
            if d.get("usage_page") == RAW_HID_USAGE_PAGE
        ]
        if not devs:
            raise RuntimeError(f"0x{vid:04X}:0x{pid:04X} Raw HID (0xFF60) not found")
        self.dev = hid.device()
        self.dev.open_path(devs[0]["path"])
        time.sleep(0.05)
        self.drain()

    def drain(self) -> None:
        self.dev.set_nonblocking(1)
        while self.dev.read(64):
            pass
        self.dev.set_nonblocking(0)

    def xfer(self, payload: list[int] | bytes, timeout_s: float = 1.0) -> bytes:
        self.drain()
        raw = bytes(payload)
        pkt = raw + b"\x00" * (32 - len(raw))
        self.dev.write(b"\x00" + pkt)
        resp = bytes(self.dev.read(64, int(timeout_s * 1000)))
        if not resp:
            raise TimeoutError(f"HID read timeout on cmd 0x{pkt[0]:02X}")
        return resp[:32]

    def close(self) -> None:
        self.dev.close()


class HidrawLinux:
    def __init__(self, vid: int, pid: int) -> None:
        self.fd = -1
        target_v = f"{vid:04X}"
        target_p = f"{pid:04X}"
        for sys_p in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
            uevent = Path(sys_p, "device/uevent")
            if not uevent.exists():
                continue
            txt = uevent.read_text(errors="ignore").upper()
            b_if = Path(sys_p, "device/../bInterfaceNumber")
            if target_v in txt and target_p in txt and b_if.exists() and b_if.read_text().strip() == "01":
                self.fd = os.open(f"/dev/{Path(sys_p).name}", os.O_RDWR | os.O_NONBLOCK)
                break
        if self.fd < 0:
            raise RuntimeError(f"Linux hidraw interface 01 for {vid:04X}:{pid:04X} not found")

    def xfer(self, payload: list[int] | bytes, timeout_s: float = 1.0) -> bytes:
        while True:
            try:
                if not os.read(self.fd, 64):
                    break
            except BlockingIOError:
                break
        raw = bytes(payload)
        pkt = raw + b"\x00" * (32 - len(raw))
        os.write(self.fd, b"\x00" + pkt)
        r, _, _ = select.select([self.fd], [], [], timeout_s)
        if not r:
            raise TimeoutError(f"hidraw timeout on cmd 0x{pkt[0]:02X}")
        return os.read(self.fd, 64)[:32]

    def close(self) -> None:
        os.close(self.fd)


def open_raw_hid():
    try:
        return HidapiRaw(MTKB_VID, MTKB_PID)
    except ImportError:
        return HidrawLinux(MTKB_VID, MTKB_PID)


def dump_vial_eeprom(t, out_dir: Path) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)

    via_r = t.xfer([0x01])
    via_proto = (via_r[1] << 8) | via_r[2]

    id_r = t.xfer([0xFE, 0x00])
    vial_proto = struct.unpack_from("<I", id_r, 0)[0]
    vial_uid = id_r[4:12].hex()

    sz = struct.unpack_from("<I", t.xfer([0xFE, 0x01]), 0)[0]
    xz_buf = bytearray()
    for blk in range((sz + 31) // 32):
        xz_buf.extend(t.xfer([0xFE, 0x02] + list(struct.pack("<I", blk))))
    xz_bytes = bytes(xz_buf[:sz])
    json_bytes = lzma.decompress(xz_bytes)
    defn = json.loads(json_bytes.decode("utf-8"))

    (out_dir / "vial_def.xz").write_bytes(xz_bytes)
    (out_dir / "ble60_vial.json").write_bytes(json_bytes)

    layers = t.xfer([0x11])[1]
    rows = int(defn["matrix"]["rows"])
    cols = int(defn["matrix"]["cols"])
    km_total = layers * rows * cols * 2
    km_raw = bytearray()
    for off in range(0, km_total, 28):
        ch = min(28, km_total - off)
        resp = t.xfer([0x12, (off >> 8) & 0xFF, off & 0xFF, ch])
        km_raw.extend(resp[4:4 + ch])
    (out_dir / "keymap_raw.bin").write_bytes(bytes(km_raw))

    decoded_layers = []
    for l in range(layers):
        layer_rows = []
        for r in range(rows):
            row_vals = [
                f"0x{struct.unpack_from('>H', km_raw, ((l * rows + r) * cols + c) * 2)[0]:04X}"
                for c in range(cols)
            ]
            layer_rows.append(row_vals)
        decoded_layers.append(layer_rows)
    (out_dir / "keymap_decoded.json").write_text(json.dumps(decoded_layers, indent=2), encoding="utf-8")

    layout_opts = struct.unpack_from(">I", t.xfer([0x02, 0x02]), 2)[0]

    macro_cnt = t.xfer([0x0C])[1]
    macro_sz = struct.unpack_from(">H", t.xfer([0x0D]), 1)[0]
    macro_raw = bytearray()
    for off in range(0, macro_sz, 28):
        ch = min(28, macro_sz - off)
        resp = t.xfer([0x0E, (off >> 8) & 0xFF, off & 0xFF, ch])
        macro_raw.extend(resp[4:4 + ch])
    (out_dir / "macros_raw.bin").write_bytes(bytes(macro_raw))

    # Vial dynamic entry counts + payloads (0xFE 0x0D)
    dyn_hdr = t.xfer([0xFE, 0x0D, 0x00])
    td_cnt, combo_cnt, ovr_cnt, alt_cnt = dyn_hdr[0], dyn_hdr[1], dyn_hdr[2], dyn_hdr[3]
    dyn_data = {
        "counts": {
            "tap_dance": td_cnt,
            "combo": combo_cnt,
            "key_override": ovr_cnt,
            "alt_repeat": alt_cnt,
            "feature_flags": f"0x{dyn_hdr[31]:02X}",
        },
        "tap_dance": [t.xfer([0xFE, 0x0D, 0x01, i]).hex() for i in range(td_cnt)],
        "combo": [t.xfer([0xFE, 0x0D, 0x03, i]).hex() for i in range(combo_cnt)],
        "key_override": [t.xfer([0xFE, 0x0D, 0x05, i]).hex() for i in range(ovr_cnt)],
    }
    (out_dir / "dynamic_entries.json").write_text(json.dumps(dyn_data, indent=2), encoding="utf-8")

    # QMK settings ID enumeration (0xFE 0x09) + reads (0xFE 0x0A)
    qsid_seen = []
    seen_set = set()
    cur = 0
    for _ in range(32):
        r = t.xfer([0xFE, 0x09] + list(struct.pack("<H", cur)))
        words = struct.unpack_from("<16H", r, 0)
        done = False
        added = False
        for w in words:
            if w == 0xFFFF:
                done = True
                break
            if w not in seen_set:
                seen_set.add(w)
                qsid_seen.append(w)
                added = True
        if done or not added:
            break
        cur = max(qsid_seen) + 1

    qmk_vals = {}
    for qsid in qsid_seen:
        val_r = t.xfer([0xFE, 0x0A] + list(struct.pack("<H", qsid)))
        qmk_vals[f"0x{qsid:04X}"] = val_r.hex()
    (out_dir / "qmk_settings.json").write_text(
        json.dumps({"qsids": [f"0x{q:04X}" for q in qsid_seen], "values": qmk_vals}, indent=2),
        encoding="utf-8",
    )

    rgblight = {
        "brightness": t.xfer([0x08, 0x80])[2],
        "effect": t.xfer([0x08, 0x81])[2],
        "speed": t.xfer([0x08, 0x82])[2],
        "hue": t.xfer([0x08, 0x83])[2],
        "sat": t.xfer([0x08, 0x83])[3],
    }
    (out_dir / "rgblight.json").write_text(json.dumps(rgblight, indent=2), encoding="utf-8")

    manifest = {
        "usb_vid": f"0x{MTKB_VID:04X}",
        "usb_pid": f"0x{MTKB_PID:04X}",
        "via_protocol": f"0x{via_proto:04X}",
        "vial_protocol": vial_proto,
        "vial_uid": vial_uid,
        "vial_xz_bytes": sz,
        "vial_xz_sha256": hashlib.sha256(xz_bytes).hexdigest(),
        "json_name": defn.get("name"),
        "json_vid": defn.get("vendorId"),
        "json_pid": defn.get("productId"),
        "lighting": defn.get("lighting"),
        "matrix": defn.get("matrix"),
        "layers": layers,
        "layout_options": f"0x{layout_opts:08X}",
        "macros": {"count": macro_cnt, "buffer_bytes": macro_sz},
        "rgblight": rgblight,
    }
    (out_dir / "backup_manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    return manifest


def find_mounted_uf2() -> Path | None:
    markers = ("INFO_UF2.TXT", "info_uf2.txt", "PLUM_UF2.TXT", "plum_uf2.txt")
    for root in [Path("/Volumes"), Path("/media"), Path("/mnt"), Path("/run/media")]:
        if not root.exists():
            continue
        for sub in root.iterdir():
            try:
                if any((sub / m).is_file() for m in markers):
                    return sub
            except PermissionError:
                continue
    return None


def copy_and_parse_uf2(uf2_mnt: Path, out_dir: Path) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    copied = []
    for fname in ("INFO_UF2.TXT", "PLUM_UF2.TXT", "INDEX.HTM", "CURRENT.UF2"):
        src = uf2_mnt / fname
        if src.is_file():
            dst = out_dir / fname
            shutil.copyfile(src, dst)
            copied.append({"name": fname, "bytes": dst.stat().st_size})

    info = {
        "uf2_mount": str(uf2_mnt),
        "copied_files": copied,
    }
    uf2_path = out_dir / "CURRENT.UF2"
    if uf2_path.is_file():
        raw = uf2_path.read_bytes()
        addrs = []
        fams = set()
        non_ff_end = 0
        max_end = 0
        blocks = []
        for off in range(0, len(raw), 512):
            if off + 512 > len(raw):
                break
            m0, m1, _, addr, plen, _, _, fam = struct.unpack_from("<IIIIIIII", raw, off)
            if m0 == 0x0A324655 and m1 == 0x9E5D5157:
                payload = raw[off + 32:off + 32 + plen]
                addrs.append(addr)
                fams.add(fam)
                if addr + plen > max_end:
                    max_end = addr + plen
                if any(b != 0xFF for b in payload) and (addr + plen) > non_ff_end:
                    non_ff_end = addr + plen
                blocks.append((addr, payload))

        if max_end > 0 and max_end <= 0x100000:
            buf = bytearray(b"\xFF" * max_end)
            for addr, payload in blocks:
                buf[addr:addr + len(payload)] = payload
            (out_dir / "stock_plum_current.bin").write_bytes(bytes(buf))
            vecs = []
            for a in range(0, len(buf) - 7, 0x1000):
                sp, rst = struct.unpack_from("<II", buf, a)
                if (0x20000000 <= sp <= 0x20020000) and (0x08000000 <= rst <= 0x08080000) and (rst & 1):
                    vecs.append({"offset": f"0x{a:06X}", "sp": f"0x{sp:08X}", "reset": f"0x{rst:08X}"})
            info["vector_tables"] = vecs

        info["uf2_blocks"] = len(blocks)
        info["current_uf2_sha256"] = hashlib.sha256(raw).hexdigest()
        info["addr_range"] = f"0x{min(addrs):08X}..0x{max_end:08X}" if addrs else None
        info["non_ff_end"] = f"0x{non_ff_end:08X}"
        info["families"] = [f"0x{f:08X}" for f in sorted(fams)]
    return info


def grab_uf2_wait(out_dir: Path, timeout_s: float) -> dict:
    deadline = time.time() + timeout_s
    uf2_mnt = None
    while time.time() <= deadline:
        uf2_mnt = find_mounted_uf2()
        if uf2_mnt is not None:
            break
        time.sleep(0.2)
    if uf2_mnt is None:
        raise TimeoutError(f"No UF2 volume (INFO_UF2.TXT / PLUM_UF2.TXT) mounted within {timeout_s:.1f}s")
    res = copy_and_parse_uf2(uf2_mnt, out_dir)
    (out_dir / "uf2_capture.json").write_text(json.dumps(res, indent=2), encoding="utf-8")
    return res


def probe_bootloader(out_dir: Path) -> dict:
    before_vols = sorted(p.name for p in Path("/Volumes").iterdir()) if Path("/Volumes").exists() else []
    t = open_raw_hid()
    resp = t.xfer([0x0B])
    t.close()
    print(f"VIA 0x0B bootloader response: {resp[:8].hex()}")

    uf2_mnt = None
    for _ in range(12):
        time.sleep(0.5)
        uf2_mnt = find_mounted_uf2()
        if uf2_mnt is not None:
            break

    if shutil.which("ioreg"):
        usb_snap = subprocess.check_output(["ioreg", "-p", "IOUSB", "-w0", "-l"], text=True)
        (out_dir / "ioreg_after_0x0b.txt").write_text(usb_snap, encoding="utf-8")

    result = {
        "via_0x0b_resp": resp[:8].hex(),
        "volumes_before": before_vols,
        "volumes_after": sorted(p.name for p in Path("/Volumes").iterdir()) if Path("/Volumes").exists() else [],
        "uf2_mount": str(uf2_mnt) if uf2_mnt else None,
        "copied_files": [],
    }

    if uf2_mnt is not None:
        result.update(copy_and_parse_uf2(uf2_mnt, out_dir))

    (out_dir / "bootloader_probe.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    return result


def main() -> int:
    p = argparse.ArgumentParser(description="MTKB60BLE read-only backup and bootloader probe")
    p.add_argument("--out", default="temp/mtkb60ble-backup", help="Backup destination directory")
    p.add_argument("--probe-bootloader", action="store_true", help="Send VIA 0x0B after backup to identify/backup bootloader")
    p.add_argument("--grab-uf2", action="store_true", help="Poll for mounted UF2 drive and copy CURRENT.UF2 + metadata immediately")
    p.add_argument("--timeout", type=float, default=30.0, help="Wait timeout seconds for --grab-uf2 (default 30)")
    args = p.parse_args()

    out_dir = Path(args.out)
    if args.grab_uf2:
        res = grab_uf2_wait(out_dir, args.timeout)
        print(json.dumps(res, indent=2))
        return 0

    t = open_raw_hid()
    try:
        manifest = dump_vial_eeprom(t, out_dir)
    finally:
        t.close()
    print(json.dumps(manifest, indent=2))

    if args.probe_bootloader:
        res = probe_bootloader(out_dir)
        print(json.dumps(res, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
