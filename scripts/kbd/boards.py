import json
import pathlib
from dataclasses import dataclass

from bin2uf2 import DK6064_TARGET, MTKB60BLE_TARGET

ROOT = pathlib.Path(__file__).resolve().parents[2]
RAW_HID_USAGE_PAGE = 0xFF60
RAW_HID_USAGE = 0x61
TEST_VID_PID = (0x1209, 0x0001)
FAMILY_CFW2 = "cfw2"
FAMILY_CFW1 = "cfw1"
FAMILY_STOCK = "stock"


@dataclass(frozen=True)
class Bootloader:
    name: str
    marker: str
    family_id: int
    app_start: int
    app_end: int
    readback: bool


@dataclass(frozen=True)
class Board:
    name: str
    product: str
    vid_pids: frozenset
    bootloader: Bootloader


PLUM = Bootloader("PlumBootloader", "PLUM_UF2.TXT", MTKB60BLE_TARGET.family_id, 0x08010000, 0x08040000, True)
TINYUF2 = Bootloader("TinyUF2", "INFO_UF2.TXT", DK6064_TARGET.family_id, 0x08010000, 0x08020000, False)
MTKB60BLE_VIAL_JSON = ROOT / "firmware" / "mtkb60ble" / "stm32" / "vial" / "mtkb60ble.vial.json"
DK6064_VIAL_JSON = ROOT / "firmware" / "dk6064" / "stm32" / "vial" / "dk6064.vial.json"


def load_vid_pid(json_path: pathlib.Path) -> tuple[int, int]:
    data = json.loads(json_path.read_text(encoding="utf-8"))
    return int(data["vendorId"], 16), int(data["productId"], 16)


MTKB60BLE = Board(
    "mtkb60ble",
    "MTKB60BLE",
    frozenset({load_vid_pid(MTKB60BLE_VIAL_JSON), (0x1915, 0x520B), TEST_VID_PID}),
    PLUM,
)
DK6064 = Board(
    "dk6064",
    "DK6064",
    frozenset({load_vid_pid(DK6064_VIAL_JSON), (0x45D4, 0x0111), (0x45D4, 0x0110)}),
    TINYUF2,
)
BOARDS = {b.name: b for b in (MTKB60BLE, DK6064)}


def firmware_family(vid_pid: tuple[int, int], bcd: int) -> str:
    if vid_pid == TEST_VID_PID or 0x9200 <= bcd <= 0x9FFF:
        return FAMILY_CFW2
    if 0x9000 <= bcd <= 0x91FF:
        return FAMILY_CFW1
    return FAMILY_STOCK


def match_board(info: dict) -> Board | None:
    if info.get("usage_page") != RAW_HID_USAGE_PAGE or info.get("usage") != RAW_HID_USAGE:
        return None
    vid_pid = (info.get("vendor_id"), info.get("product_id"))
    product = str(info.get("product_string") or "")
    for board in BOARDS.values():
        if vid_pid in board.vid_pids and (not product or product.startswith(board.product)):
            return board
    return None


def board_for_uf2_family(family_id: int) -> list[Board]:
    return [b for b in BOARDS.values() if b.bootloader.family_id == family_id]
