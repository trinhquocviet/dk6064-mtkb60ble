# `scripts/kbdctl.py` and `scripts/kbd/`

Host CLI for both keyboards (**MTKB60BLE**, **DK6064**) over the Vial/VIA Raw HID interface (`usage page 0xFF60`, `usage 0x61`, 32-byte reports). It replaces `scripts/mtkb60ble/mtkb60ble_cli.py`. Needs the Python package `hidapi` (`pip install hidapi`). Output is one JSON object per run on stdout; errors are `{"error": ...}` on stderr with exit code `1`.

## Usage

```bash
python3 scripts/kbdctl.py list
python3 scripts/kbdctl.py info
python3 scripts/kbdctl.py status
python3 scripts/kbdctl.py battery --fresh
python3 scripts/kbdctl.py boot --unlock --wait
python3 scripts/kbdctl.py reboot --unlock
python3 scripts/kbdctl.py flash firmware/mtkb60ble/stm32/build/mtkb60ble.uf2 --unlock
python3 scripts/kbdctl.py --board dk6064 info
```

`--board {mtkb60ble,dk6064}` and `--path <hid path>` pick one keyboard when several are connected.

| Command | `cfw2` (rebuilt `2.x`) | `cfw1` (old `1.0.x_cfw`) | `stock` |
| --- | --- | --- | --- |
| `list` | all matching keyboards with board, firmware family, VID:PID, `bcdDevice`, HID path | same | same |
| `info` | identity + VIA protocol + Vial protocol/UID + uptime + `version` | same | `version` is `null` |
| `version` | `0xFD 0x10` | `0xFD 0x10` (old layout) | error |
| `status` | `0xFD 0x01` | `0xFD 0x01` telemetry v1 | error |
| `battery [--fresh]` | `0xFD 0x08` | `0xFD 0x08` (old layout) | error |
| `fault`, `mode`, `set-power`, `led-test` | `0xFD 0x09/02/03/0A` | error | error |
| `unlock` | Vial unlock: hold the keys it names until done | no-op (always unlocked) | no-op |
| `boot [--unlock] [--wait]` | `0xFD 0xB0` (needs unlock) | `0xFD 0xB0` | VIA `0x0B` (stock may ignore it: hold `ESC` while plugging in) |
| `reboot [--unlock]` | `0xFD 0xB1`, firmware `>= 2.0.1` only (needs unlock) | error | error |
| `flash IMAGE [--unlock] [--backup DIR \| --no-backup]` | validate UF2, jump to the bootloader if its drive is absent, back up the drive files (Plum only), copy, wait for the keyboard to return | same | same (after a manual bootloader entry) |

`flash` picks the board from the UF2 family ID (`0xABCDF401` Plum = MTKB60BLE, `0x57755A57` TinyUF2 = DK6064) and refuses blocks outside the bootloader's app range. Default backup folder: `temp/backups/<board>-<UTC time>/` (git-ignored). TinyUF2 cannot read the flash back, so DK6064 gets no backup.

## `scripts/kbd/boards.py`: boards and firmware families

| Symbol | Signature | Purpose |
| --- | --- | --- |
| `ROOT`, `RAW_HID_USAGE_PAGE`, `RAW_HID_USAGE`, `TEST_VID_PID` | constants | Repository root, Raw HID filter `0xFF60/0x61`, pid.codes test ID `0x1209:0x0001` (early rebuilt builds) |
| `FAMILY_CFW2`, `FAMILY_CFW1`, `FAMILY_STOCK` | `"cfw2"`, `"cfw1"`, `"stock"` | Firmware protocol families |
| `Bootloader` | dataclass `(name, marker, family_id, app_start, app_end, readback)` | UF2 bootloader facts: drive marker file, UF2 family ID, allowed app address range (end exclusive), whether `CURRENT.UF2` holds real flash |
| `Board` | dataclass `(name, product, vid_pids, bootloader)` | Keyboard identity: product string prefix and accepted USB IDs |
| `PLUM`, `TINYUF2` | `Bootloader` | Plum: `PLUM_UF2.TXT`, family from `bin2uf2.MTKB60BLE_TARGET` (`0xABCDF401`), `0x08010000..0x08040000`, readback. TinyUF2: `INFO_UF2.TXT`, family from `bin2uf2.DK6064_TARGET` (`0x57755A57`), `0x08010000..0x08020000`, no readback. The family IDs live only in `scripts/bin2uf2.py` |
| `MTKB60BLE_VIAL_JSON`, `load_vid_pid` | `(json_path) -> (vid, pid)` | Reads `vendorId`/`productId` from the MTKB60BLE `vial.json` (single USB ID source) |
| `MTKB60BLE`, `DK6064`, `BOARDS` | `Board`, `dict[str, Board]` | MTKB60BLE: `vial.json` ID, `0x1915:0x520B`, test ID; product `MTKB60BLE`. DK6064: `0x45D4:0x0111`, `0x45D4:0x0110`; product `DK6064` |
| `firmware_family` | `(vid_pid, bcd) -> str` | `cfw2` for the test ID or `bcdDevice 0x9200..0x9FFF`; `cfw1` for `0x9000..0x91FF`; else `stock`. Applies to both boards: the old DK6064 `1.0.3_cfw` (`0x9103`) reads `cfw1`, the new DK6064 firmware (`cfw2`, `bcdDevice 0x92xx`) reads `cfw2` |
| `match_board` | `(info: dict) -> Board \| None` | hidapi entry -> board when usage page/usage, VID:PID and product prefix (or empty product) match |
| `board_for_uf2_family` | `(family_id) -> list[Board]` | Boards whose bootloader uses that UF2 family |

## `scripts/kbd/transport.py`: HID access

| Symbol | Signature | Purpose |
| --- | --- | --- |
| `REPORT_SIZE`, `READ_TIMEOUT_MS`, `DRAIN_TIMEOUT_MS`, `MAX_DRAIN_REPORTS`, `MAX_STALE_REPLIES` | `32`, `1000`, `10`, `32`, `4` | Report width, bounded open-drain cap, and read timing |
| `pad` | `(payload) -> bytes` | Pads to 32 bytes; `ValueError` when longer |
| `Target` | dataclass `(board, family, bcd, vid_pid, path)`, `as_dict()` | One detected keyboard |
| `find_targets` | `(devices, board=None, path=None) -> list[Target]` | Filters hidapi entries with `match_board`, optional board name and HID path |
| `select_target` | `(devices, board=None, path=None) -> Target` | Exactly one target, else `RuntimeError` (`No matching` / `Multiple`) |
| `reply_matches` | `(packet, resp) -> bool` | Accepts the reply to this packet: any reply for Vial `0xFE`; `0xFF` rejections; `0xFD` replies only with the same sub-command; else the same first byte |
| `import_hid` | `() -> module` | Imports `hid`, with a clear error when `hidapi` is missing |
| `HidLink` | `(path, hid_module=None)`, `exchange(packet) -> bytes`, `close()` | Opens the device with either binding (`hid.Device(path=...)` or `hid.device().open_path()`), drains stale reports (macOS), writes one report and skips up to 4 stale replies; short or missing replies raise `RuntimeError` |

## `scripts/kbd/via.py`: VIA/Vial commands common to all firmware

| Symbol | Signature | Purpose |
| --- | --- | --- |
| `Exchange` | `Callable[[bytes], bytes]` | One request/reply round trip (dependency injected into every command) |
| `build_protocol_req`, `decode_protocol` | `0x01` -> `int` | VIA protocol version (`0x0009` Vial host mode) |
| `build_uptime_req`, `decode_uptime` | `0x02 0x01` -> `int \| None` | Uptime in ms (big-endian), `None` when unsupported |
| `build_vial_id_req`, `decode_vial_id` | `0xFE 0x00` -> `dict` | Vial protocol and 8-byte UID |
| `build_unlock_status_req`, `build_unlock_start_req`, `build_unlock_poll_req`, `build_lock_req` | `0xFE 0x05/06/07/08` | Vial unlock status, start, poll, lock |
| `decode_unlock`, `decode_unlock_keys` | `-> dict`, `-> list[(row, col)]` | Unlock state (`unlocked`, `in_progress`, `counter`) and the unlock key positions from `0xFE 0x05` (ends at `0xFF`) |
| `build_bootloader_req` | `0x0B` | VIA bootloader jump |
| `read_identity` | `(exchange) -> dict` | `via_protocol`, `vial_protocol`, `vial_uid`, `uptime_ms` |
| `unlock` | `(exchange, timeout_s, sleep, notify) -> dict` | Returns at once when unlocked; else names the keys through `notify`, starts the unlock and polls every 100 ms until unlocked or `timeout_s` (`RuntimeError`) |

## `scripts/kbd/cfw2.py`: rebuilt firmware vendor protocol (`0xFD`)

| Symbol | Signature | Purpose |
| --- | --- | --- |
| `REBOOT_MIN_VERSION` | `(2, 1, 0)` | First firmware with `0xFD 0xB1` |
| `ALLOWED_BLE_CMDS`, `MODE_MAP`, `MODE_NAMES`, `STATE_NAMES` | constants | BLE command allowlist (`0x04, 0x07..0x0A`, never `0x0E`), override modes, power state names |
| `check_resp` | `(resp, sub) -> bytes` | Common reply check: length, `0xFD`, sub-command; a rejection raises with an unlock hint |
| `build_status_req`, `decode_status_resp`, `cmd_status` | `0xFD 0x01` | Telemetry: state, flags (`vbus_present`, `active_is_usb`, `wk_pin_high`, `usb_suspended`, `ble_reconnecting`, `unlocked`), override, clock, timers, counters |
| `build_mode_req`, `decode_mode_resp`, `cmd_mode` | `0xFD 0x02` | Read (`0xFF`) or set (`0..2`, needs unlock) the transport override |
| `build_set_power_req`, `decode_set_power_resp`, `cmd_set_power` | `0xFD 0x03` | Range-checked light STOP / deep sleep / BLE wake / LED / debounce settings (needs unlock); without `--debounce-flags` it sets `0`, symmetric |
| `build_ble_cmd_req` | `(cmd) -> bytes` | `0xFD 0x04` with the allowlist enforced |
| `build_battery_req`, `decode_battery_resp`, `cmd_battery` | `0xFD 0x08` | Battery `pct`, `vdda_mv`, `vref_raw`, samples, NV slots; `fresh` asks for a new sample |
| `build_fault_req`, `decode_fault_resp`, `cmd_fault` | `0xFD 0x09` | Fault guard record (`BKP1R..BKP4R`) |
| `build_led_test_req`, `cmd_led_test` | `0xFD 0x0A` | LED test (`mask 1..3`, `1..5000 ms`, needs unlock) |
| `build_version_req`, `decode_version_resp`, `cmd_version` | `0xFD 0x10` | `version` `x.y.z_cfw`, `version_tuple`, `git_hash`, `bcd_device` |
| `supports_reboot` | `(version) -> bool` | `version_tuple >= REBOOT_MIN_VERSION` |
| `build_boot_req`, `cmd_boot` | `0xFD 0xB0` | Jump to the UF2 bootloader (needs unlock) |
| `build_reboot_req`, `cmd_reboot` | `0xFD 0xB1` | Restart the application (needs unlock; `2.0.1+`) |
| `BLE_NAME_MAX`, `BLE_NAME_READ`, `BLE_NAME_SET`, `BLE_NAME_CACHED`, `BLE_NAME_POLLS`, `BLE_NAME_POLL_S` | `16`, `0x00`, `0x01`, `0xFF`, `20`, `0.05` | Name limit, `0xFD 0x12` operations, poll count and spacing |
| `encode_ble_name` | `(name) -> bytes` | Trims, normalises to NFC, rejects control and invisible characters and more than 16 UTF-8 bytes |
| `build_ble_name_req`, `decode_ble_name_resp`, `cmd_ble_name` | `0xFD 0x12` | Read or set the BLE name; a set is read back from the radio and compared. Separate errors for unsupported firmware, locked keyboard, silent radio and a lost write |

Every `cmd_*` raises `RuntimeError` on a `0xFF` reply (locked or rejected) or a wrong header.

## `scripts/kbd/cfw1.py`: old `1.0.x_cfw` protocol (both boards)

| Symbol | Signature | Purpose |
| --- | --- | --- |
| `STATE_NAMES`, `MODE_NAMES`, `STATUS_FMT`, `BATTERY_FMT` | constants | Old state numbering (`0` USB .. `4` soft-lock), `<BBBBBBBBHHHIIIHBB>` telemetry v1 at offset 2, `<BHHHHIB>` battery at offset 3 |
| `build_status_req`, `decode_status_resp`, `cmd_status` | `0xFD 0x01` | Telemetry v1 (`schema` instead of a status byte) |
| `build_version_req`, `decode_version_resp`, `cmd_version` | `0xFD 0x10` | `x.y.z_cfw`, NV and Vial versions, host mode, git hash, dirty flag; requires the `cfw` tag |
| `build_battery_req`, `decode_battery_resp`, `cmd_battery` | `0xFD 0x08` | `pct`, `raw_adc`, `vbat_mv`, `vdda_mv`, `vref_raw`, samples, last BLE level |
| `build_boot_req`, `cmd_boot` | `0xFD 0xB0` | Bootloader jump; no unlock needed |

## `scripts/kbd/uf2.py`: bootloader drive and images

| Symbol | Signature | Purpose |
| --- | --- | --- |
| `BLOCK_SIZE`, `MAX_PAYLOAD_SIZE`, `COPY_RESET_ERRNOS` (magics and `UF2_FLAG_FAMILY` imported from `scripts/bin2uf2.py`, the single source of the UF2 format) | constants | UF2 block size (`512`), max payload bytes per block (`476`), and the copy errors (`EIO`, `ENXIO`, `ENOENT`, `ENODEV`) that mean the bootloader reset after the last block |
| `uf2_family` | `(data) -> int` | Family ID of the first block |
| `validate` | `(data, bootloader) -> int` | Checks size, magics, family flag and ID, payload size `1..476`, address range, and that every block number `0..total-1` appears once in any order (`bin2uf2.py` writes block 0 last); returns the block count |
| `default_roots`, `find_drive` | `() -> list[Path]`, `(bootloader, roots=None) -> Path \| None` | Mount roots (`/Volumes`; `/media/$USER`, `/run/media/$USER`, `/media`) and the first drive holding the marker file (any case) |
| `wait_drive` | `(bootloader, timeout_s, sleep, present=True, finder=find_drive)` | Polls every 0.5 s until the drive appears (or disappears) or the timeout |
| `backup_drive` | `(drive, dest) -> list[str]` | Copies the visible top-level drive files (`CURRENT.UF2`, `INDEX.HTM`, marker) |
| `copy_image` | `(image, drive) -> bool` | Copies the UF2 and syncs; `False` when the copy ended with a bootloader reset error |

## `scripts/kbd/radio.py`: radio version and update (`0xFD 0x13`)

| Symbol | Signature | Purpose |
| --- | --- | --- |
| `LinkStatus` | dataclass `(state, answer_type, answer, info)` | Decoded poll reply; `info` is `None` until the radio answered |
| `build_radio_req`, `build_radio_send` | `(op, body=b"")`, `(msg, payload) -> bytes` | Requests; a loader message is at most 26 bytes |
| `decode_radio_status` | `(resp) -> LinkStatus` | Raises when the firmware has no radio update support |
| `RadioUpdater` | `(exchange, sleep, log)` | `info`, `open`, `upload`, `confirm`, `close`. Every block waits for its answer and is sent again up to 4 times |
| `flash_radio` | `(updater, image, board) -> dict` | Whole update: board check, upload, start, version check, confirm. The link is always closed |

## `scripts/kbdctl.py`: CLI

| Symbol | Signature | Purpose |
| --- | --- | --- |
| `DRIVE_TIMEOUT_S`, `REENUM_TIMEOUT_S`, `UNLOCK_TIMEOUT_S`, `BACKUP_ROOT` | `30`, `20`, `30`, `temp/backups` | Wait limits and default backup root |
| `Deps` | dataclass `(enumerate, open_link, sleep, find_drive, log)` | Injected side effects (tests replace them) |
| `Session` | `(target, deps)`, `exchange(packet)`, `close()` | Opens one `HidLink` lazily and reuses it for every packet of a run |
| `unsupported`, `require` | `(cmd, target) -> RuntimeError`, `(target, cmd, *families)` | Uniform "not supported by <board> <family> firmware" error |
| `read_version` | `(session) -> dict \| None` | Family-specific version query; `None` for stock |
| `do_unlock`, `do_info`, `do_status`, `do_battery` | `(session, ...) -> dict` | Command handlers dispatching by firmware family; `do_info` reports a failed version query as `{"error": ...}` instead of failing (older `0.x_cfw` builds) |
| `do_boot` | `(session, unlock_first) -> dict` | `cfw2`/`cfw1` `0xFD 0xB0` (a `cfw2` rejection suggests `--unlock`); stock: VIA `0x0B` plus the `ESC` hint |
| `do_reboot` | `(session, unlock_first) -> dict` | `0xFD 0xB1` after checking the version is `>= 2.0.1` |
| `do_ble_name` | `(session, name, unlock_first) -> dict` | `kbdctl.py ble-name [NAME \| --clear] [--unlock]`; without a name it only reads |
| `do_radio` | `(session, image_path, unlock_first) -> dict` | `kbdctl.py radio-info` and `kbdctl.py radio-flash <file>.upd [--unlock]`. The file is checked before the keyboard is opened |
| `wait_for_drive`, `wait_for_keyboard` | `(deps, bootloader) -> Path`, `(deps, board) -> dict \| None` | Bootloader drive wait (error on timeout); keyboard re-enumeration wait after a flash |
| `do_flash` | `(args, deps) -> dict` | Board from UF2 family (+ `--board`), validate, boot if needed, backup, copy, wait for drive removal and the keyboard |
| `build_parser`, `run_target_cmd`, `main` | argparse setup, per-target dispatch, entry point `(argv=None, deps=None) -> int` | JSON output; `RuntimeError`/`ValueError`/`OSError` -> stderr JSON and exit `1` |

Tests: `firmware/mtkb60ble/stm32/tests/test_kbdctl.py` (run by `make -C firmware/mtkb60ble/stm32 test`).
