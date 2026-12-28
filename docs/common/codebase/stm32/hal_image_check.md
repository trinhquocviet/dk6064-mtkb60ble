# `firmware/common/stm32/src/hal/image_check.c` & `image_check.h`

## Purpose
Unified canonical bytewise CRC-32/MPEG-2 calculator and boot integrity verifier for boot image validation (`0x1C` CRC / `0x20` length), designed to share `hw_crc32_mpeg2_words` with Sector 3 NV v5 slot verification (`hal/flash_store.c`, planned WP-04).

## Data Structures & Constants
| Symbol | Type | Purpose / Constraints |
| --- | --- | --- |
| `image_check_result_t` | `enum` | `IMAGE_CHECK_OK` (`0`), `IMAGE_CHECK_UNSTAMPED` (`1`), `IMAGE_CHECK_BAD` (`2`) |

## Public Functions
| Function | Parameters & Return | Behavior, Side Effects & Critical Sections |
| --- | --- | --- |
| `hw_crc32_mpeg2_words` | `(const uint32_t *words, uint32_t word_count, uint32_t skip_idx_a, uint32_t skip_idx_b) -> uint32_t` | Computes standard bytewise CRC-32/MPEG-2 (`0x04C11DB7`, init `0xFFFFFFFF`, no reflection/xorout). Hardware path enables `CRCEN`, resets `CRC->CR`, writes `__REV(word)` into `CRC->DR` (substituting `0` at `skip_idx_a`/`skip_idx_b`), and restores `CRCEN`. Host path (`#ifdef HOST_TEST`) runs a bytewise oracle verified against `"12345678" -> 0x49E3C2FB` and `"123456789" -> 0x0376E6E7`. |
| `image_check_verify` | `(const uint8_t *base) -> image_check_result_t` | Reads little-endian `crc` at `+0x1C` and `len` at `+0x20`. Permits `IMAGE_CHECK_UNSTAMPED` when both are `0`; rejects `IMAGE_CHECK_BAD` if `len < 0x200`, `len > 0x10000`, `(len & 3) != 0`, or CRC mismatch across `len >> 2` words skipping indices `7` and `8`. |

## Hardware Registers & Notes
- Touches `RCC->AHB1ENR_CRCEN`, `CRC->CR`, `CRC->DR`.
- Feeding `__REV(word)` aligns STM32 MSB-first 32-bit word shifting with standard bytewise CRC-32/MPEG-2 order.
