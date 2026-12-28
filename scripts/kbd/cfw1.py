import struct

from kbd.transport import pad
from kbd.via import Exchange

STATE_NAMES = {0: "USB_ACTIVE", 1: "BLE_ACTIVE", 2: "BLE_LIGHT_STOP", 3: "BLE_DEEP_SLEEP", 4: "SOFT_LOCK"}
MODE_NAMES = {0: "auto", 1: "force_usb", 2: "force_ble"}
STATUS_FMT = "<BBBBBBBBHHHIIIHBB"
BATTERY_FMT = "<BHHHHIB"


def _check(resp: bytes, sub: int, status_byte: bool = True) -> bytes:
    if resp[0] != 0xFD or resp[1] != sub or (status_byte and resp[2] != 0x00):
        raise RuntimeError(f"Command 0xFD 0x{sub:02X} failed or unsupported: {resp[:4].hex()}")
    return resp


def build_status_req() -> bytes:
    return pad(bytes((0xFD, 0x01)))


def build_version_req() -> bytes:
    return pad(bytes((0xFD, 0x10)))


def build_battery_req() -> bytes:
    return pad(bytes((0xFD, 0x08, 0x00)))


def build_boot_req() -> bytes:
    return pad(bytes((0xFD, 0xB0)))


def decode_status_resp(resp: bytes) -> dict:
    r = _check(resp, 0x01, status_byte=False)
    (
        schema, state, vbus, active_usb, override, wk, sysclk, led_flags,
        light_ms, deep_sec, wake_ms, stops, deeps, ble_tx, rx_total, slots, last_wake,
    ) = struct.unpack_from(STATUS_FMT, r, 2)
    return {
        "schema": schema,
        "state": STATE_NAMES.get(state, f"UNKNOWN({state})"),
        "vbus_present": bool(vbus),
        "active_is_usb": bool(active_usb),
        "override": MODE_NAMES.get(override, f"UNKNOWN({override})"),
        "wk_pin_high": bool(wk),
        "sysclk_mhz": sysclk,
        "led_flags": led_flags,
        "light_stop_ms": light_ms,
        "deep_sleep_sec": deep_sec,
        "ble_wake_ms": wake_ms,
        "stop_count": stops,
        "deep_sleep_count": deeps,
        "ble_tx_frames": ble_tx,
        "uart_rx_total": rx_total,
        "nv_slots_used": slots,
        "last_wake_src": last_wake,
    }


def decode_version_resp(resp: bytes) -> dict:
    r = _check(resp, 0x10)
    if r[14:17] != b"cfw":
        raise RuntimeError("Version reply has no 'cfw' tag")
    return {
        "version": f"{r[3]}.{r[4]}.{r[5]}_cfw",
        "version_tuple": [r[3], r[4], r[5]],
        "nv_version": r[6],
        "vial_protocol": r[7],
        "host_mode": "via" if r[8] else "vial",
        "git_hash": f"{struct.unpack_from('>I', r, 9)[0]:08x}",
        "dirty": bool(r[13]),
    }


def decode_battery_resp(resp: bytes) -> dict:
    r = _check(resp, 0x08)
    pct, raw_adc, vbat_mv, vdda_mv, vref_raw, count, last_ble = struct.unpack_from(BATTERY_FMT, r, 3)
    return {
        "pct": pct,
        "raw_adc": raw_adc,
        "vbat_mv": vbat_mv,
        "vdda_mv": vdda_mv,
        "vref_raw": vref_raw,
        "sample_count": count,
        "last_ble_tx_pct": last_ble,
    }


def cmd_status(exchange: Exchange) -> dict:
    return decode_status_resp(exchange(build_status_req()))


def cmd_version(exchange: Exchange) -> dict:
    return decode_version_resp(exchange(build_version_req()))


def cmd_battery(exchange: Exchange) -> dict:
    return decode_battery_resp(exchange(build_battery_req()))


def cmd_boot(exchange: Exchange) -> dict:
    exchange(build_boot_req())
    return {"bootloader_jump": True}
