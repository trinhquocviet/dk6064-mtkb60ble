# `firmware/common/nrf51/src/bond_store.c` & `bond_store.h`

## Purpose
Wear-levelled 4-page ping-pong NV storage (`0x3C000..0x3CFFF`) persisting active channel (`0..2`), 3 independent host bond slots (LTK, EDIV, RAND, key size, peer address/IRK, GATT `sys_attr`), the custom BLE name, and deterministic per-channel static random BLE addresses derived from `NRF_FICR->DEVICEADDR`. 100% host-testable with mock flash under `-DHOST_TEST`.

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `BOND_STORE_MAGIC`, `BOND_STORE_VERSION` | `0x4D54424EU`, `1U` | Record header validation magic and schema version |
| `bond_slot_t` | `120 B` `struct` | `{ valid, addr_type, peer_addr[6], ltk[16], ediv, rand[8], key_size, enc_flags, peer_irk[16], sys_attr_len, reserved[3], sys_attr[64] }` (`_Static_assert == 120 B`) |
| `bond_record_t` | `376 B` `struct` | `{ magic, version, active_ch, reserved, seq, slots[3], crc32 }` (`94` words, `_Static_assert == 376 B`) |
| `bond_page_t` | `396 B` `struct` | What one NV page holds: `{ bond_record_t bonds; name[16]; name_crc32 }`. `bonds` keeps its layout, version and CRC, so older firmware still reads the bonds and ignores the name (`_Static_assert` on the `376` offset and the size) |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `bond_store_init` | `void -> void` | Scans all 4 NV pages (`0x3C000..0x3CC00`), validates magic/version/seq/IEEE CRC-32 (`0xEDB88320`), and loads the valid record with highest `seq` (defaults to `active_ch = 0`, all slots empty if blank/corrupt). |
| `bond_store_poll` | `void -> void` | Non-blocking state machine driving `sd_flash_page_erase()` -> `sd_flash_write()` to `(cur_page + 1) % 4` whenever dirty, retrying on `NRF_ERROR_BUSY`. |
| `bond_store_on_sys_evt` | `(uint32_t evt_id) -> void` | Handles `NRF_EVT_FLASH_OPERATION_SUCCESS` (advances erase -> write -> idle) and `NRF_EVT_FLASH_OPERATION_ERROR` (`retry_or_drop()`: retries up to `BOND_STORE_RETRY_LIMIT`, then drops the dirty flag so sleep is never deadlocked). |
| `mark_dirty` (static) | `void -> void` | Sets dirty and clears the error retry counter. Every user-visible setter (active channel, slot, `sys_attr`, clear) calls it. |
| `retry_or_drop` (static) | `void -> void` | Shared by the synchronous erase/write error path and the `NRF_EVT_FLASH_OPERATION_ERROR` event path. Increments the retry counter and drops dirty once it reaches `BOND_STORE_RETRY_LIMIT`. |
| `bond_store_is_busy` | `void -> bool` | True if a flash erase/write is in flight or un-flushed dirty changes exist. |
| `bond_store_get_active_ch`, `bond_store_set_active_ch` | `void -> uint8_t` / `(uint8_t ch) -> void` | Reads/updates active channel (`0..2`) and marks dirty if changed. |
| `bond_store_get_slot`, `bond_store_set_slot` | `(uint8_t ch) -> const bond_slot_t *` / `(ch, slot) -> void` | Reads/writes a channel's bond slot (`0..2`) and marks dirty. |
| `bond_store_update_sys_attr` | `(uint8_t ch, const uint8_t *data, uint16_t len) -> void` | Updates stored CCCD `sys_attr` only if slot is valid and payload actually changed. |
| `bond_store_clear_slot` | `(uint8_t ch) -> void` | Zeroes a channel's bond slot (`0x04` unpair) and marks dirty. |
| `bond_store_get_channel_addr` | `(uint8_t ch, uint8_t out_addr[6]) -> void` | XORs `NRF_FICR->DEVICEADDR[0..1]` with channel-unique salt and sets `out_addr[5] \|= 0xC0` so channels `0..2` present 3 independent static random BLE addresses (`MTKB60BLE-1..3`). |
| `bond_store_seq` | `void -> uint32_t` | Returns active monotonic sequence number. |
| `bond_store_get_name` | `void -> const uint8_t *` | Custom BLE name, 16 bytes, zero padded. All zero means the board default. |
| `bond_store_set_name` | `(const uint8_t name[BLE_NAME_MAX]) -> void` | Replaces the name and marks dirty; no flash write when it did not change. |
| `bond_store_commit_offline` | `void -> void` | Writes pending changes at once with `NRF_NVMC`. Only for 2.4 GHz mode, where the SoftDevice is off and `bond_store_poll()` does not run. Blocks for one page erase plus 99 words. |
| `bond_store_test_reset`, `bond_store_test_set_ficr_addr`, `bond_store_test_set_fail_next_op`, `bond_store_test_set_busy_count`, `bond_store_test_flash_ptr`, `bond_store_test_erase_count`, `bond_store_test_current_page` | `HOST_TEST` helpers | Mock flash controls simulating `NRF_ERROR_BUSY`, flash errors, wear-level page tracking, and `FICR->DEVICEADDR`. |
| `bond_store_test_reset`, `bond_store_test_set_ficr_addr`, `bond_store_test_set_fail_next_op`, `bond_store_test_flash_ptr`, `bond_store_test_erase_count`, `bond_store_test_current_page` | `HOST_TEST` helpers | Reset 4-page mock flash, seed virtual `FICR->DEVICEADDR`, inject flash failure, and inspect mock flash memory, erase count, and active page index. |
| `bond_store_test_set_sync_fail` | `(bool fail) -> void` (`HOST_TEST`) | Makes mock erase and write return `NRF_ERROR_INTERNAL` directly, to exercise the synchronous error budget (`test_bond_store_sync_error_budget`). |

## Hardware Registers & Notes
- While the SoftDevice is enabled all NV writes run through S130 `sd_flash_page_erase()` and `sd_flash_write()` (`NRF_NVMC` is protected). `bond_store_commit_offline()` uses `NRF_NVMC` directly and must only run with the SoftDevice off.
- A wrong `name_crc32` (page written by older firmware, or power lost while the last words were written) clears only the name; the bonds stay.
- `NRF_FICR->DEVICEADDR[0..1]` (`0x100000A4..0x100000A8`) provides factory unique seed per chip.

## AUD-143 salted channel address

| Symbol | Signature / value | Purpose |
| --- | --- | --- |
| `bond_store_get_salt` | `(uint8_t ch) -> uint8_t` | Returns `bond_slot_t.reserved[0]` (0 for empty or pre-AUD-143 records, so today's address is kept). |
| `bond_store_get_channel_addr_salted` | `(uint8_t ch, uint8_t salt, uint8_t out_addr[6]) -> void` | Channel address with `salt` XORed into byte 3; top two bits of byte 5 stay `11` (static random). Salt 0 equals `bond_store_get_channel_addr` for an unpaired slot. |

- `bond_store_get_channel_addr` now uses the slot salt. No record version or layout change.
