from dataclasses import dataclass

from kbd.boards import Board, firmware_family, match_board

REPORT_SIZE = 32
READ_TIMEOUT_MS = 1000
DRAIN_TIMEOUT_MS = 10
MAX_DRAIN_REPORTS = 32
MAX_STALE_REPLIES = 4


def pad(payload: bytes) -> bytes:
    if len(payload) > REPORT_SIZE:
        raise ValueError("Payload exceeds 32-byte Raw HID packet")
    return payload.ljust(REPORT_SIZE, b"\x00")


@dataclass(frozen=True)
class Target:
    board: Board
    family: str
    bcd: int
    vid_pid: tuple[int, int]
    path: bytes

    def as_dict(self) -> dict:
        return {
            "board": self.board.name,
            "firmware": self.family,
            "vid_pid": f"{self.vid_pid[0]:04x}:{self.vid_pid[1]:04x}",
            "bcd_device": f"0x{self.bcd:04X}",
            "path": self.path.decode("utf-8", "replace") if isinstance(self.path, bytes) else str(self.path),
        }


def _norm_path(path: bytes | str) -> bytes:
    return path.encode("utf-8") if isinstance(path, str) else path


def find_targets(devices: list[dict], board: str | None = None, path: str | None = None) -> list[Target]:
    found = []
    for info in devices:
        matched = match_board(info)
        if matched is None or (board is not None and matched.name != board):
            continue
        if path is not None and _norm_path(info.get("path", b"")) != _norm_path(path):
            continue
        vid_pid = (info["vendor_id"], info["product_id"])
        bcd = int(info.get("release_number") or 0)
        found.append(Target(matched, firmware_family(vid_pid, bcd), bcd, vid_pid, _norm_path(info["path"])))
    return found


def select_target(devices: list[dict], board: str | None = None, path: str | None = None) -> Target:
    found = find_targets(devices, board, path)
    if not found:
        raise RuntimeError("No matching keyboard Raw HID (0xFF60/0x61) device found")
    if len(found) > 1:
        raise RuntimeError(f"Multiple keyboards matched ({len(found)}); use --board or --path")
    return found[0]


def reply_matches(packet: bytes, resp: bytes) -> bool:
    if packet[0] == 0xFE or resp[0] == 0xFF:
        return True
    if packet[0] == 0xFD:
        return resp[0] == 0xFD and resp[1] == packet[1]
    return resp[0] == packet[0]


def import_hid():
    try:
        import hid
    except ImportError as exc:
        raise RuntimeError("Python package 'hidapi' is missing (pip install hidapi)") from exc
    return hid


class HidLink:
    def __init__(self, path: bytes, hid_module=None) -> None:
        hid = hid_module or import_hid()
        if hasattr(hid, "Device"):
            self._dev = hid.Device(path=path)
        else:
            self._dev = hid.device()
            self._dev.open_path(path)
        for _ in range(MAX_DRAIN_REPORTS):
            if not self._read(DRAIN_TIMEOUT_MS):
                break

    def _read(self, timeout_ms: int) -> bytes:
        resp = self._dev.read(REPORT_SIZE, timeout_ms)
        return bytes(resp) if resp else b""

    def exchange(self, packet: bytes) -> bytes:
        if len(packet) != REPORT_SIZE:
            raise ValueError("HID packet must be 32 bytes")
        self._dev.write(b"\x00" + packet)
        for _ in range(MAX_STALE_REPLIES):
            resp = self._read(READ_TIMEOUT_MS)
            if len(resp) != REPORT_SIZE:
                raise RuntimeError(f"Short or timed-out HID response ({len(resp)} bytes)")
            if reply_matches(packet, resp):
                return resp
        raise RuntimeError(f"No reply matching command 0x{packet[0]:02X}")

    def close(self) -> None:
        self._dev.close()
