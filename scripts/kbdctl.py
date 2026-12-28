#!/usr/bin/env python3

import argparse
import datetime
import json
import pathlib
import sys
import time
from collections.abc import Callable
from dataclasses import dataclass, field

from kbd import cfw1, cfw2, radio, uf2, via
from kbd.boards import BOARDS, FAMILY_CFW1, FAMILY_CFW2, ROOT, board_for_uf2_family
from kbd.transport import HidLink, Target, find_targets, import_hid, select_target
from radio_image import parse_update

DRIVE_TIMEOUT_S = 30.0
REENUM_TIMEOUT_S = 20.0
UNLOCK_TIMEOUT_S = 30.0
BACKUP_ROOT = ROOT / "temp" / "backups"


@dataclass
class Deps:
    enumerate: Callable[[], list[dict]] = field(default_factory=lambda: lambda: import_hid().enumerate())
    open_link: Callable[[bytes], object] = HidLink
    sleep: Callable[[float], None] = time.sleep
    find_drive: Callable = uf2.find_drive
    log: Callable[[str], None] = lambda msg: print(msg, file=sys.stderr)


class Session:
    def __init__(self, target: Target, deps: Deps) -> None:
        self.target = target
        self.deps = deps
        self._link = None

    def exchange(self, packet: bytes) -> bytes:
        if self._link is None:
            self._link = self.deps.open_link(self.target.path)
        return self._link.exchange(packet)

    def close(self) -> None:
        if self._link is not None:
            self._link.close()
            self._link = None


def unsupported(cmd: str, target: Target) -> RuntimeError:
    return RuntimeError(f"'{cmd}' is not supported by {target.board.name} {target.family} firmware")


def require(target: Target, cmd: str, *families: str) -> None:
    if target.family not in families:
        raise unsupported(cmd, target)


def read_version(s: Session) -> dict | None:
    if s.target.family == FAMILY_CFW2:
        return cfw2.cmd_version(s.exchange)
    if s.target.family == FAMILY_CFW1:
        return cfw1.cmd_version(s.exchange)
    return None


def do_unlock(s: Session) -> dict:
    if s.target.family != FAMILY_CFW2:
        return {"unlocked": True}

    def notify(keys: list[tuple[int, int]]) -> None:
        pos = ", ".join(f"row {r} col {c}" for r, c in keys)
        s.deps.log(f"Hold the unlock keys ({pos}) until unlocked...")

    return via.unlock(s.exchange, UNLOCK_TIMEOUT_S, s.deps.sleep, notify)


def do_info(s: Session) -> dict:
    out = s.target.as_dict()
    out.update(via.read_identity(s.exchange))
    try:
        out["version"] = read_version(s)
    except RuntimeError as exc:
        out["version"] = {"error": str(exc)}
    return out


def do_status(s: Session) -> dict:
    require(s.target, "status", FAMILY_CFW2, FAMILY_CFW1)
    return cfw2.cmd_status(s.exchange) if s.target.family == FAMILY_CFW2 else cfw1.cmd_status(s.exchange)


def do_battery(s: Session, fresh: bool) -> dict:
    require(s.target, "battery", FAMILY_CFW2, FAMILY_CFW1)
    if s.target.family == FAMILY_CFW2:
        return cfw2.cmd_battery(s.exchange, fresh=fresh)
    return cfw1.cmd_battery(s.exchange)


def do_boot(s: Session, unlock_first: bool) -> dict:
    if s.target.family == FAMILY_CFW2:
        if unlock_first:
            do_unlock(s)
        try:
            return cfw2.cmd_boot(s.exchange)
        except RuntimeError as exc:
            raise RuntimeError(f"{exc}; run again with --unlock") from exc
    if s.target.family == FAMILY_CFW1:
        return cfw1.cmd_boot(s.exchange)
    try:
        s.exchange(via.build_bootloader_req())
    except RuntimeError:
        pass
    s.deps.log("Stock firmware may ignore the VIA bootloader command; if no drive appears, hold ESC while plugging in USB.")
    return {"bootloader_jump": "requested"}


def do_reboot(s: Session, unlock_first: bool) -> dict:
    version = read_version(s) if s.target.family == FAMILY_CFW2 else None
    if version is None or not cfw2.supports_reboot(version):
        need = ".".join(str(v) for v in cfw2.REBOOT_MIN_VERSION)
        raise RuntimeError(f"'reboot' needs {s.target.board.name} firmware >= {need}_cfw (running {s.target.family})")
    if unlock_first:
        do_unlock(s)
    try:
        return cfw2.cmd_reboot(s.exchange)
    except RuntimeError as exc:
        raise RuntimeError(f"{exc}; run again with --unlock") from exc


def do_ble_name(s: Session, name: str | None, unlock_first: bool) -> dict:
    if name is not None and unlock_first:
        do_unlock(s)
    try:
        return cfw2.cmd_ble_name(s.exchange, s.deps.sleep, name)
    except RuntimeError as exc:
        if "locked" in str(exc):
            raise RuntimeError(f"{exc}; run again with --unlock") from exc
        raise


def do_radio(s: Session, image_path: str | None, unlock_first: bool) -> dict:
    image = parse_update(pathlib.Path(image_path).read_bytes()) if image_path is not None else None
    updater = radio.RadioUpdater(s.exchange, s.deps.sleep, s.deps.log)
    try:
        updater.status()
    except RuntimeError as exc:
        raise RuntimeError("This keyboard firmware has no radio update support") from exc
    if image is None:
        info = updater.info()
        if info is None:
            raise RuntimeError("The radio did not answer; its firmware may be too old")
        return info
    if unlock_first:
        do_unlock(s)
    try:
        return radio.flash_radio(updater, image, s.target.board.name)
    except RuntimeError as exc:
        if "locked" in str(exc):
            raise RuntimeError(f"{exc}; run again with --unlock") from exc
        raise


def wait_for_drive(deps: Deps, bootloader) -> pathlib.Path:
    drive = uf2.wait_drive(bootloader, DRIVE_TIMEOUT_S, deps.sleep, finder=deps.find_drive)
    if drive is None:
        raise RuntimeError(f"{bootloader.name} drive ({bootloader.marker}) did not appear")
    return drive


def wait_for_keyboard(deps: Deps, board: str) -> dict | None:
    waited = 0.0
    while waited < REENUM_TIMEOUT_S:
        found = find_targets(deps.enumerate(), board)
        if found:
            return found[0].as_dict()
        deps.sleep(0.5)
        waited += 0.5
    return None


def do_flash(args: argparse.Namespace, deps: Deps) -> dict:
    image = pathlib.Path(args.image)
    data = image.read_bytes()
    candidates = board_for_uf2_family(uf2.uf2_family(data))
    if args.board is not None:
        candidates = [b for b in candidates if b.name == args.board]
    if len(candidates) != 1:
        raise RuntimeError("UF2 family does not match exactly one board; check the file or --board")
    board = candidates[0]
    blocks = uf2.validate(data, board.bootloader)
    drive = deps.find_drive(board.bootloader)
    if drive is None:
        target = select_target(deps.enumerate(), board.name, args.path)
        session = Session(target, deps)
        try:
            do_boot(session, args.unlock)
        finally:
            session.close()
        drive = wait_for_drive(deps, board.bootloader)
    out = {"board": board.name, "image": image.name, "blocks": blocks, "drive": str(drive)}
    if board.bootloader.readback and not args.no_backup:
        stamp = datetime.datetime.now(datetime.UTC).strftime("%Y%m%dT%H%M%SZ")
        dest = pathlib.Path(args.backup) if args.backup else BACKUP_ROOT / f"{board.name}-{stamp}"
        out["backup"] = {"dir": str(dest), "files": uf2.backup_drive(drive, dest)}
    out["copy_clean"] = uf2.copy_image(image, drive)
    uf2.wait_drive(board.bootloader, DRIVE_TIMEOUT_S, deps.sleep, present=False, finder=deps.find_drive)
    out["keyboard"] = wait_for_keyboard(deps, board.name)
    return out


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="DK6064 / MTKB60BLE keyboard control over Raw HID")
    parser.add_argument("--board", choices=sorted(BOARDS), default=None)
    parser.add_argument("--path", default=None, help="HID path when several keyboards match")
    sub = parser.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    sub.add_parser("info")
    sub.add_parser("version")
    sub.add_parser("status")
    p_batt = sub.add_parser("battery")
    p_batt.add_argument("--fresh", action="store_true")
    sub.add_parser("fault")
    p_mode = sub.add_parser("mode")
    p_mode.add_argument("target", nargs="?", choices=sorted(cfw2.MODE_MAP), default=None)
    p_pwr = sub.add_parser("set-power")
    p_pwr.add_argument("--light-stop-ms", type=int, required=True)
    p_pwr.add_argument("--deep-sleep-sec", type=int, required=True)
    p_pwr.add_argument("--ble-wake-ms", type=int, required=True)
    p_pwr.add_argument("--led-flags", type=int, required=True)
    p_pwr.add_argument("--debounce-ms", type=int, default=5)
    p_pwr.add_argument("--debounce-flags", type=int, default=0)
    p_led = sub.add_parser("led-test")
    p_led.add_argument("--mask", type=int, default=3)
    p_led.add_argument("--duration-ms", type=int, default=500)
    sub.add_parser("unlock")
    for name in ("boot", "reboot"):
        p = sub.add_parser(name)
        p.add_argument("--unlock", action="store_true", help="Run the Vial unlock first (hold the unlock keys)")
    p_boot = sub.choices["boot"]
    p_boot.add_argument("--wait", action="store_true", help="Wait for the bootloader drive")
    p_name = sub.add_parser("ble-name", help="Read or change the BLE device name")
    group = p_name.add_mutually_exclusive_group()
    group.add_argument("name", nargs="?", default=None, help="New name, up to 16 UTF-8 bytes")
    group.add_argument("--clear", action="store_true", help="Use the default name again")
    p_name.add_argument("--unlock", action="store_true", help="Run the Vial unlock first (hold the unlock keys)")
    sub.add_parser("radio-info", help="Read the radio firmware version")
    p_radio = sub.add_parser("radio-flash", help="Update the radio firmware over USB")
    p_radio.add_argument("image", help="nrf51_radio.upd from the radio build")
    p_radio.add_argument("--unlock", action="store_true", help="Run the Vial unlock first (hold the unlock keys)")
    p_flash = sub.add_parser("flash")
    p_flash.add_argument("image")
    p_flash.add_argument("--unlock", action="store_true")
    p_flash.add_argument("--backup", default=None, help="Backup folder for the drive files (default temp/backups/)")
    p_flash.add_argument("--no-backup", action="store_true")
    return parser


def run_target_cmd(args: argparse.Namespace, s: Session) -> dict:
    t = s.target
    if args.cmd == "info":
        return do_info(s)
    if args.cmd == "version":
        version = read_version(s)
        if version is None:
            raise unsupported("version", t)
        return version
    if args.cmd == "status":
        return do_status(s)
    if args.cmd == "battery":
        return do_battery(s, args.fresh)
    if args.cmd == "unlock":
        return do_unlock(s)
    if args.cmd == "boot":
        out = do_boot(s, args.unlock)
        if args.wait:
            s.close()
            out["drive"] = str(wait_for_drive(s.deps, t.board.bootloader))
        return out
    if args.cmd == "reboot":
        return do_reboot(s, args.unlock)
    require(t, args.cmd, FAMILY_CFW2)
    if args.cmd == "ble-name":
        return do_ble_name(s, "" if args.clear else args.name, args.unlock)
    if args.cmd == "radio-info":
        return do_radio(s, None, False)
    if args.cmd == "radio-flash":
        return do_radio(s, args.image, args.unlock)
    if args.cmd == "fault":
        return cfw2.cmd_fault(s.exchange)
    if args.cmd == "mode":
        return cfw2.cmd_mode(s.exchange, args.target)
    if args.cmd == "set-power":
        return cfw2.cmd_set_power(
            s.exchange, args.light_stop_ms, args.deep_sleep_sec, args.ble_wake_ms,
            args.led_flags, args.debounce_ms, args.debounce_flags,
        )
    return cfw2.cmd_led_test(s.exchange, args.mask, args.duration_ms)


def main(argv: list[str] | None = None, deps: Deps | None = None) -> int:
    args = build_parser().parse_args(argv)
    deps = deps or Deps()
    try:
        if args.cmd == "list":
            out = [t.as_dict() for t in find_targets(deps.enumerate(), args.board, args.path)]
        elif args.cmd == "flash":
            out = do_flash(args, deps)
        else:
            session = Session(select_target(deps.enumerate(), args.board, args.path), deps)
            try:
                out = run_target_cmd(args, session)
            finally:
                session.close()
    except (RuntimeError, ValueError, OSError) as exc:
        print(json.dumps({"error": str(exc)}), file=sys.stderr)
        return 1
    print(json.dumps(out, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
