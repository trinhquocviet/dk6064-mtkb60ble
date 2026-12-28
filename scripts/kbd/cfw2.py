import struct
import unicodedata
from collections.abc import Callable

from kbd.transport import REPORT_SIZE, pad
from kbd.via import Exchange

REBOOT_MIN_VERSION = (2, 0, 1)
BLE_NAME_MAX = 16
BLE_NAME_READ = 0x00
BLE_NAME_SET = 0x01
BLE_NAME_CACHED = 0xFF
BLE_NAME_POLLS = 20
BLE_NAME_POLL_S = 0.05
ALLOWED_BLE_CMDS = frozenset({0x04, 0x07, 0x08, 0x09, 0x0A})
MODE_MAP = {"auto": 0, "usb": 1, "ble": 2}
MODE_NAMES = {0: "auto", 1: "force_usb", 2: "force_ble"}
STATE_NAMES = {
    0: "USB_ACTIVE",
    1: "USB_SUSPENDED",
    2: "BLE_ACTIVE",
    3: "BLE_LIGHT_STOP",
    4: "BLE_DEEP_SLEEP",
    5: "SOFT_LOCK",
}


def check_resp(resp: bytes, expected_sub: int) -> bytes:
    if len(resp) != REPORT_SIZE:
        raise ValueError(f"Expected {REPORT_SIZE}-byte response, got {len(resp)}")
    if resp[0] == 0xFF:
        raise RuntimeError(f"Command 0xFD 0x{expected_sub:02X} rejected or locked (0xFF)")
    if resp[0] != 0xFD or resp[1] != expected_sub or resp[2] != 0x00:
        raise RuntimeError(
            f"Unexpected response header: {resp[0]:02X} {resp[1]:02X} {resp[2]:02X}"
        )
    return resp


def build_status_req() -> bytes:
    return pad(bytes((0xFD, 0x01)))


def build_mode_req(mode: int | None) -> bytes:
    if mode is None:
        return pad(bytes((0xFD, 0x02, 0xFF)))
    if mode not in (0, 1, 2):
        raise ValueError(f"Invalid override mode: {mode}")
    return pad(bytes((0xFD, 0x02, mode)))


def build_set_power_req(
    light_stop_ms: int,
    deep_sleep_sec: int,
    ble_wake_ms: int,
    led_flags: int,
    debounce_ms: int = 5,
    debounce_flags: int = 0,
) -> bytes:
    if not (10 <= light_stop_ms <= 60000):
        raise ValueError("light_stop_ms must be 10..60000")
    if not (0 <= deep_sleep_sec <= 65535):
        raise ValueError("deep_sleep_sec must be 0..65535")
    if not (0 <= ble_wake_ms <= 500):
        raise ValueError("ble_wake_ms must be 0..500")
    if not (1 <= debounce_ms <= 20):
        raise ValueError("debounce_ms must be 1..20")
    payload = struct.pack(
        "<BBHHHBBB",
        0xFD,
        0x03,
        light_stop_ms,
        deep_sleep_sec,
        ble_wake_ms,
        led_flags & 0x07,
        debounce_ms,
        debounce_flags & 0x01,
    )
    return pad(payload)


def build_ble_cmd_req(cmd: int) -> bytes:
    if cmd not in ALLOWED_BLE_CMDS:
        raise ValueError(f"BLE command 0x{cmd:02X} forbidden by allowlist")
    return pad(bytes((0xFD, 0x04, cmd)))


def build_battery_req(fresh: bool = False) -> bytes:
    return pad(bytes((0xFD, 0x08, 1 if fresh else 0)))


def build_fault_req() -> bytes:
    return pad(bytes((0xFD, 0x09)))


def build_led_test_req(mask: int, duration_ms: int) -> bytes:
    if (mask & 0x03) == 0 or (mask & ~0x03) != 0:
        raise ValueError("LED mask must use bits 0..1 and be non-zero")
    if not (1 <= duration_ms <= 5000):
        raise ValueError("duration_ms must be 1..5000")
    return pad(struct.pack("<BBBH", 0xFD, 0x0A, mask, duration_ms))


def build_boot_req() -> bytes:
    return pad(bytes((0xFD, 0xB0)))


def decode_status_resp(resp: bytes) -> dict:
    r = check_resp(resp, 0x01)
    flags = r[4]
    light_stop_ms, deep_sleep_sec, ble_wake_ms = struct.unpack_from("<HHH", r, 10)
    stop_count, deep_sleep_cnt, forced_sleep_cnt, ble_tx, uart_rx = struct.unpack_from(
        "<IHHII", r, 16
    )
    return {
        "state": STATE_NAMES.get(r[3], f"UNKNOWN({r[3]})"),
        "vbus_present": bool(flags & 0x01),
        "active_is_usb": bool(flags & 0x02),
        "wk_pin_high": bool(flags & 0x04),
        "usb_suspended": bool(flags & 0x08),
        "ble_reconnecting": bool(flags & 0x10),
        "unlocked": bool(flags & 0x20),
        "override": MODE_NAMES.get(r[5], f"UNKNOWN({r[5]})"),
        "sysclk_mhz": r[6],
        "led_flags": r[7],
        "last_wake_src": r[8],
        "nv_slots_used": r[9],
        "light_stop_ms": light_stop_ms,
        "deep_sleep_sec": deep_sleep_sec,
        "ble_wake_ms": ble_wake_ms,
        "stop_count": stop_count,
        "deep_sleep_count": deep_sleep_cnt,
        "forced_sleep_count": forced_sleep_cnt,
        "ble_tx_frames": ble_tx,
        "uart_rx_total": uart_rx,
    }


def decode_mode_resp(resp: bytes) -> dict:
    r = check_resp(resp, 0x02)
    return {
        "override": MODE_NAMES.get(r[3], f"UNKNOWN({r[3]})"),
        "active_is_usb": bool(r[4]),
    }


def decode_set_power_resp(resp: bytes) -> dict:
    r = check_resp(resp, 0x03)
    light_stop_ms, deep_sleep_sec, ble_wake_ms = struct.unpack_from("<HHH", r, 3)
    return {
        "light_stop_ms": light_stop_ms,
        "deep_sleep_sec": deep_sleep_sec,
        "ble_wake_ms": ble_wake_ms,
        "led_flags": r[9],
        "debounce_ms": r[10],
        "debounce_flags": r[11],
    }


def decode_battery_resp(resp: bytes) -> dict:
    r = check_resp(resp, 0x08)
    vdda_mv, vref_raw, sample_count, nv_slots = struct.unpack_from("<HHIH", r, 6)
    return {
        "pct": r[3],
        "last_ble_tx_pct": r[4],
        "calibrated": bool(r[5]),
        "vdda_mv": vdda_mv,
        "vref_raw": vref_raw,
        "sample_count": sample_count,
        "nv_slots_used": nv_slots,
    }


def decode_fault_resp(resp: bytes) -> dict:
    r = check_resp(resp, 0x09)
    magic_consec, ipsr, pc, total_count = struct.unpack_from("<IIII", r, 3)
    return {
        "magic": f"0x{magic_consec & 0xFFFF0000:08X}",
        "consecutive_faults": magic_consec & 0xFFFF,
        "ipsr": ipsr,
        "pc": f"0x{pc:08X}",
        "total_count": total_count,
    }


def cmd_status(exchange: Exchange) -> dict:
    return decode_status_resp(exchange(build_status_req()))


def cmd_mode(exchange: Exchange, mode: str | None = None) -> dict:
    mode_val = MODE_MAP[mode] if mode is not None else None
    return decode_mode_resp(exchange(build_mode_req(mode_val)))


def cmd_set_power(
    exchange: Exchange,
    light_stop_ms: int,
    deep_sleep_sec: int,
    ble_wake_ms: int,
    led_flags: int,
    debounce_ms: int = 5,
    debounce_flags: int = 0,
) -> dict:
    req = build_set_power_req(
        light_stop_ms, deep_sleep_sec, ble_wake_ms, led_flags, debounce_ms, debounce_flags
    )
    return decode_set_power_resp(exchange(req))


def cmd_battery(exchange: Exchange, fresh: bool = False) -> dict:
    return decode_battery_resp(exchange(build_battery_req(fresh=fresh)))


def cmd_fault(exchange: Exchange) -> dict:
    return decode_fault_resp(exchange(build_fault_req()))


def cmd_led_test(exchange: Exchange, mask: int, duration_ms: int) -> dict:
    r = check_resp(exchange(build_led_test_req(mask, duration_ms)), 0x0A)
    dur = struct.unpack_from("<H", r, 4)[0]
    return {"mask": r[3], "duration_ms": dur}


def cmd_boot(exchange: Exchange) -> dict:
    check_resp(exchange(build_boot_req()), 0xB0)
    return {"bootloader_jump": True}


def build_version_req() -> bytes:
    return pad(bytes((0xFD, 0x10)))


def build_reboot_req() -> bytes:
    return pad(bytes((0xFD, 0xB1)))


def decode_version_resp(resp: bytes) -> dict:
    r = check_resp(resp, 0x10)
    return {
        "version": f"{r[3]}.{r[4]}.{r[5]}_cfw",
        "version_tuple": [r[3], r[4], r[5]],
        "git_hash": r[6:14].split(b"\x00", 1)[0].decode("ascii", "replace"),
        "bcd_device": f"0x{struct.unpack_from('<H', r, 14)[0]:04X}",
    }


def cmd_version(exchange: Exchange) -> dict:
    return decode_version_resp(exchange(build_version_req()))


def supports_reboot(version: dict) -> bool:
    return tuple(version["version_tuple"]) >= REBOOT_MIN_VERSION


def cmd_reboot(exchange: Exchange) -> dict:
    check_resp(exchange(build_reboot_req()), 0xB1)
    return {"reboot": True}


def encode_ble_name(name: str) -> bytes:
    text = unicodedata.normalize("NFC", name.strip())
    if any(unicodedata.category(ch) in ("Cc", "Cf", "Cs") for ch in text):
        raise ValueError("BLE name must not contain control or invisible characters")
    raw = text.encode("utf-8")
    if len(raw) > BLE_NAME_MAX:
        raise ValueError(f"BLE name uses {len(raw)} UTF-8 bytes (max {BLE_NAME_MAX})")
    return raw


def build_ble_name_req(op: int, raw: bytes = b"") -> bytes:
    return pad(bytes((0xFD, 0x12, op, len(raw))) + raw)


def decode_ble_name_resp(resp: bytes) -> bytes | None:
    r = check_resp(resp, 0x12)
    return r[4 : 4 + BLE_NAME_MAX].split(b"\x00", 1)[0] if r[3] == 1 else None


def _ask_radio_name(exchange: Exchange, sleep: Callable[[float], None], op: int, raw: bytes = b"") -> bytes:
    check_resp(exchange(build_ble_name_req(op, raw)), 0x12)
    for _ in range(BLE_NAME_POLLS):
        sleep(BLE_NAME_POLL_S)
        name = decode_ble_name_resp(exchange(build_ble_name_req(BLE_NAME_CACHED)))
        if name is not None:
            return name
    raise RuntimeError("The radio did not answer; its firmware may be too old for custom BLE names")


def cmd_ble_name(exchange: Exchange, sleep: Callable[[float], None], name: str | None = None) -> dict:
    raw = encode_ble_name(name) if name is not None else None
    try:
        decode_ble_name_resp(exchange(build_ble_name_req(BLE_NAME_CACHED)))
    except RuntimeError as exc:
        raise RuntimeError("This firmware does not support custom BLE names") from exc
    if raw is not None:
        _ask_radio_name(exchange, sleep, BLE_NAME_SET, raw)
    stored = _ask_radio_name(exchange, sleep, BLE_NAME_READ)
    if raw is not None and stored != raw:
        raise RuntimeError("The radio did not keep the new BLE name")
    return {"ble_name": stored.decode("utf-8", "replace"), "default": not stored}
