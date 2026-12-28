from collections.abc import Callable
from dataclasses import dataclass

from radio_image import HEADER_LEN, RadioImage

from kbd.cfw2 import check_resp
from kbd.transport import pad
from kbd.via import Exchange

SUB = 0x13
OP_INFO = 0x00
OP_OPEN = 0x01
OP_CONFIRM = 0x02
OP_SEND = 0x03
OP_CLOSE = 0x04
OP_POLL = 0xFF
LINK_OPEN = 2
MSG_HELLO = 0x01
MSG_BEGIN = 0x02
MSG_DATA = 0x03
MSG_END = 0x04
MSG_BOOT = 0x05
BLOCK = 24
PAYLOAD_MAX = 26
IMAGE_STATES = {0: "none", 1: "trial", 2: "confirmed", 3: "rejected"}
BOARD_IDS = {"mtkb60ble": 1, "dk6064": 2}
LOADER_ERRORS = {
    1: "bad image header",
    2: "image is for another board",
    3: "image size is wrong",
    4: "block out of order",
    5: "checksum does not match",
    6: "image start is invalid",
    7: "flash write failed",
    8: "no image to start",
}
OPEN_TRIES = 6
OPEN_POLLS = 75
POLL_S = 0.02
ANSWER_POLLS = 1500
ANSWER_POLL_S = 0.001
SEND_TRIES = 4
INFO_TRIES = 8
INFO_POLLS = 20
CONFIRM_TRIES = 3


@dataclass(frozen=True)
class LinkStatus:
    state: int
    answer_type: int
    answer: bytes
    info: dict | None


def build_radio_req(op: int, body: bytes = b"") -> bytes:
    return pad(bytes((0xFD, SUB, op)) + body)


def build_radio_send(msg: int, payload: bytes) -> bytes:
    if len(payload) > PAYLOAD_MAX:
        raise ValueError(f"Loader message is too long ({len(payload)} bytes)")
    return build_radio_req(OP_SEND, bytes((msg, len(payload))) + payload)


def decode_radio_status(resp: bytes) -> LinkStatus:
    r = check_resp(resp, SUB)
    info = None
    if r[22] == 1:
        board, major, minor, patch, state = r[23:28]
        info = {"board_id": board, "version": f"{major}.{minor}.{patch}", "image": IMAGE_STATES.get(state, str(state))}
    return LinkStatus(r[3], r[4], bytes(r[6 : 6 + min(r[5], 16)]), info)


class RadioUpdater:
    def __init__(self, exchange: Exchange, sleep: Callable[[float], None], log: Callable[[str], None]) -> None:
        self._exchange = exchange
        self._sleep = sleep
        self._log = log

    def _op(self, op: int) -> None:
        check_resp(self._exchange(build_radio_req(op)), SUB)

    def status(self) -> LinkStatus:
        return decode_radio_status(self._exchange(build_radio_req(OP_POLL)))

    def info(self, tries: int = INFO_TRIES) -> dict | None:
        for _ in range(tries):
            self._op(OP_INFO)
            for _ in range(INFO_POLLS):
                found = self.status().info
                if found is not None:
                    return found
                self._sleep(POLL_S)
        return None

    def open(self) -> dict:
        for _ in range(OPEN_TRIES):
            self._op(OP_OPEN)
            for _ in range(OPEN_POLLS):
                st = self.status()
                if st.state == LINK_OPEN and st.answer_type == MSG_HELLO and len(st.answer) == 7:
                    a = st.answer
                    return {"loader": a[1], "board_id": a[2], "image": IMAGE_STATES.get(a[3], str(a[3]))}
                self._sleep(POLL_S)
        raise RuntimeError("The radio loader did not answer; the radio needs one SWD flash with nrf51_full.hex first")

    def close(self) -> None:
        self._op(OP_CLOSE)

    def confirm(self) -> None:
        self._op(OP_CONFIRM)

    def ask(self, msg: int, payload: bytes = b"") -> bytes:
        for _ in range(SEND_TRIES):
            check_resp(self._exchange(build_radio_send(msg, payload)), SUB)
            for _ in range(ANSWER_POLLS):
                st = self.status()
                if st.state != LINK_OPEN:
                    raise RuntimeError("The keyboard closed the radio link")
                if st.answer_type == msg and st.answer:
                    return st.answer
                self._sleep(ANSWER_POLL_S)
        raise RuntimeError("The radio loader stopped answering; run the command again")

    def ask_ok(self, msg: int, payload: bytes = b"") -> bytes:
        answer = self.ask(msg, payload)
        if answer[0] != 0:
            raise RuntimeError(f"Radio loader: {LOADER_ERRORS.get(answer[0], f'error {answer[0]}')}")
        return answer

    def upload(self, image: RadioImage) -> None:
        if len(image.header) != HEADER_LEN:
            raise ValueError("Bad radio image header")
        self.ask_ok(MSG_BEGIN, image.header)
        shown = -1
        offset = 0
        while offset < len(image.app):
            block = image.app[offset : offset + BLOCK]
            answer = self.ask_ok(MSG_DATA, (offset // 4).to_bytes(2, "little") + block)
            offset += len(block)
            if int.from_bytes(answer[1:3], "little") * 4 != offset:
                raise RuntimeError("Radio loader lost its place; run the command again")
            percent = offset * 100 // len(image.app)
            if percent // 10 != shown:
                shown = percent // 10
                self._log(f"Radio update {percent}%")
        self.ask_ok(MSG_END)


def flash_radio(updater: RadioUpdater, image: RadioImage, board: str) -> dict:
    if image.board != BOARD_IDS[board]:
        raise RuntimeError(f"This radio file is not for {board}")
    before = updater.info(tries=2)
    try:
        loader = updater.open()
        if loader["board_id"] != image.board:
            raise RuntimeError("The radio reports another board; stopped before writing")
        updater.upload(image)
        updater.ask_ok(MSG_BOOT)
    finally:
        updater.close()
    version = ".".join(map(str, image.version))
    started = updater.info()
    if started is None or started["version"] != version:
        raise RuntimeError("The new radio firmware did not start; run radio-flash again")
    after = started
    for _ in range(CONFIRM_TRIES):
        updater.confirm()
        after = updater.info()
        if after is not None and after["image"] == "confirmed":
            break
    if after is None or after["image"] != "confirmed":
        raise RuntimeError("The new radio firmware runs but was not confirmed; run radio-flash again")
    return {"board": board, "before": before, "loader": loader["loader"], "after": after}
