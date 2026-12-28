import struct
from collections.abc import Callable

from kbd.transport import pad

Exchange = Callable[[bytes], bytes]


def build_protocol_req() -> bytes:
    return pad(b"\x01")


def build_uptime_req() -> bytes:
    return pad(b"\x02\x01")


def build_vial_id_req() -> bytes:
    return pad(b"\xFE\x00")


def build_unlock_status_req() -> bytes:
    return pad(b"\xFE\x05")


def build_unlock_start_req() -> bytes:
    return pad(b"\xFE\x06")


def build_unlock_poll_req() -> bytes:
    return pad(b"\xFE\x07")


def build_lock_req() -> bytes:
    return pad(b"\xFE\x08")


def build_bootloader_req() -> bytes:
    return pad(b"\x0B")


def decode_protocol(resp: bytes) -> int:
    if resp[0] != 0x01:
        raise RuntimeError(f"Unexpected VIA protocol reply {resp[:3].hex()}")
    return (resp[1] << 8) | resp[2]


def decode_uptime(resp: bytes) -> int | None:
    if resp[0] != 0x02 or resp[1] != 0x01:
        return None
    return struct.unpack_from(">I", resp, 2)[0]


def decode_vial_id(resp: bytes) -> dict:
    if resp[0] == 0xFF:
        return {"vial_protocol": None, "vial_uid": None}
    return {"vial_protocol": struct.unpack_from("<I", resp, 0)[0], "vial_uid": resp[4:12].hex()}


def decode_unlock(resp: bytes) -> dict:
    return {"unlocked": bool(resp[0]), "in_progress": bool(resp[1]), "counter": resp[2]}


def decode_unlock_keys(resp: bytes) -> list[tuple[int, int]]:
    keys = []
    for i in range(2, 32, 2):
        if resp[i] == 0xFF or resp[i + 1] == 0xFF:
            break
        keys.append((resp[i], resp[i + 1]))
    return keys


def read_identity(exchange: Exchange) -> dict:
    out = {"via_protocol": f"0x{decode_protocol(exchange(build_protocol_req())):04X}"}
    out.update(decode_vial_id(exchange(build_vial_id_req())))
    out["uptime_ms"] = decode_uptime(exchange(build_uptime_req()))
    return out


def unlock(
    exchange: Exchange,
    timeout_s: float,
    sleep: Callable[[float], None],
    notify: Callable[[list[tuple[int, int]]], None],
) -> dict:
    status = exchange(build_unlock_status_req())
    if status[0]:
        return {"unlocked": True}
    notify(decode_unlock_keys(status))
    exchange(build_unlock_start_req())
    waited = 0.0
    while waited < timeout_s:
        state = decode_unlock(exchange(build_unlock_poll_req()))
        if state["unlocked"]:
            return {"unlocked": True}
        sleep(0.1)
        waited += 0.1
    raise RuntimeError("Unlock timed out: hold the unlock keys until the counter reaches 0")
