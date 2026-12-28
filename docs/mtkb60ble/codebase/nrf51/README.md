# `firmware/mtkb60ble/nrf51/` — MTKB60BLE Radio Build Unit

MTKB60BLE build of the `nRF51822-QFAA` `S130 v2.0.1` BLE HID firmware (`TNT-BT M V2` module). Shared sources and the linker script live in `firmware/common/nrf51/` ([common README](../../../common/codebase/nrf51/README.md)). This folder keeps the board header, build config, host tests and the 2.4 GHz core (`rf24/`).

Purpose: replaces the stock application (`RC-1` suspected MPU HardFault in `sleep_enter` (`Inference`), `RC-2` active `UART0` + `P0.00` pull-up fight (`[VERIFIED]` registers), `RC-5` missing `FD 02` link hints) while preserving the flashed MBR (`0x00000`) and Nordic SoftDevice `S130 v2.0.1` (`0x01000..0x1AFFF`).

## Memory Map (`nRF51822-QFAA`)

| Region | Address Range | Size | Owner / Notes |
| --- | --- | --- | --- |
| MBR | `0x00000000..0x00000FFF` | `4 KB` | Nordic MBR (preserved on chip) |
| SoftDevice `S130 v2.0.1` | `0x00001000..0x0001AFFF` | `104 KB` | `FWID=0x0087` (preserved on chip) |
| Radio loader | `0x0001B000..0x0001BFFF` | `4 KB` | Updates the app over USB, see [loader.md](../../../common/codebase/nrf51/loader.md) |
| Custom App Flash | `0x0001C000..0x0003BBFF` | `127 KB` (`0x1FC00`) | Linked in `firmware/common/nrf51/ld/nrf51822_s130_v2.ld` |
| Image record | `0x0003BC00..0x0003BFFF` | `1 KB` | Version, length, CRC-32 and confirmation of the app |
| NV Bond Store | `0x0003C000..0x0003CFFF` | `4 KB` (4 × `1024 B` pages) | 4-page ping-pong CRC-32 store (pages `240..243`, within `0x3C000..0x3FFFF`) |
| 2.4G Bond Store | `0x0003D000..0x0003DFFF` | `4 KB` (pages `244..247`) | Used only with `ENABLE_RF24=1`; see [rf24.md](../../../common/codebase/rf24/rf24.md) |
| Reserved Flash | `0x0003E000..0x0003FFFF` | `8 KB` | `0x3E000..0x3EFFF` reserved for 2.4G, rest unused |
| SoftDevice RAM | `0x20000000..0x2000207F` | `0x2080` (`8,320 B`) | Verified `app_ram_base <= 0x20002080` at `sd_ble_enable()` (S130 requires `0x20002078` on hardware) |
| App RAM + Stack | `0x20002080..0x20003FFF` | `8,064 B` (`0x1F80`) | `_estack = 0x20004000` |

## Vendored Third-Party Headers & Licenses

- `firmware/third_party/nrf51_s130/s130/`: Nordic `S130 v2.0.1` API headers (`s130_nrf51_2.0.1_license-agreement.txt`, Nordic SoftDevice License + BSD-5-clause headers, zero GPL).
- `firmware/third_party/nrf51_s130/mdk/`: Nordic `nrfx v2.0.0` MDK headers (`nrf.h`, `nrf51.h`, `nrf51_bitfields.h`, `nrf51_deprecated.h`, `compiler_abstraction.h`, `system_nrf51.h`, `system_nrf.h`, `LICENSE-nrfx` BSD-3-Clause).
- `firmware/third_party/cmsis/core_cm0.h`: ARM `CMSIS_5 5.9.0` Cortex-M0 core header (`Apache-2.0`).

## Board Unit Registry

| Item | Source | Documentation |
| --- | --- | --- |
| Board header (pins, BLE names) | `src/board_nrf51.h` | [board.md](./board.md) |
| Build config (`RECEIVER`) | `config.mk` | [rf24.md](../../../common/codebase/rf24/rf24.md) |
| 2.4 GHz radio core | `firmware/common/rf24/src/` | [rf24.md](../../../common/codebase/rf24/rf24.md) |
| Shared modules and constants | `firmware/common/nrf51/src/` | [common README](../../../common/codebase/nrf51/README.md) |

## Flash Program and Rollback

SWD procedure for writing the app region and restoring stock (hardware-verified): [`docs/mtkb60ble/nrf51-flash-rollback.md`](../../nrf51-flash-rollback.md). Every nRF51 SWD write requires a verified local backup first.

## Build & Host Verification

```sh
make -C firmware/mtkb60ble/nrf51 clean all test
```

- Enforces zero inline comments across the board unit and `firmware/common/nrf51/` (`Makefile`, `config.mk`, `ld/*.ld`, `src/*.{c,h}`, `tests/*.c`).
- `ram-base-check` (prerequisite of `all` and `test`) compares linker `ORIGIN(RAM)` with `APP_RAM_BASE_ADDR` and fails on mismatch.
- `elf-check` (prerequisite of `test`) validates `build/nrf51_ble.bin` (`len <= 0x1FC00`, `0x20002080 < SP <= 0x20004000`, aligned reset Thumb vector in `0x1C000..0x1C000+len`).
- `tests/test_nrf51_proto.c` runs under ASan/UBSan against `ble_hid.c` + shared S130 stubs (`ENABLE_RF24=0` and `ENABLE_RF24=1`).
- Reference image sizes: `nrf51_ble` `10,312 B`, `nrf51_logitech` `26,944 B`, `nrf51_old` `18,432 B`.
