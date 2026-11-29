# Firmware

| Path | Content | Status |
| --- | --- | --- |
| [`dk6064/`](./dk6064/) | Custom STM32F401RBT6 firmware for the DK6064 (bare-metal + TinyUSB, Vial) | 0.4.0_cfw, running on hardware |
| [`mtkb60ble/`](./mtkb60ble/) | Custom STM32F401RBT6 firmware for the MTKB60BLE (PlumBootloader, Vial v6) | 0.9.0_cfw, running on hardware; verification in progress |
| [`third_party/`](./third_party/) | Shared vendored code: CMSIS headers (STM32F401), TinyUSB 0.17.0 subset | Used by every board |

## Conventions for a board directory

```
firmware/<board>/
  Makefile            # THIRD_PARTY := ../third_party, SCRIPTS := ../../scripts, VIAL_JSON, VIAL_UID
  ld/                 # linker script (app base must match the board's bootloader)
  src/board_<board>.h # pins, clocks, USB IDs — the main board-specific file
  src/hal/ src/keyboard/ src/protocol/
  vial/<board>.vial.json   # Vial definition source of truth
  tests/              # host unit tests + Vial JSON checks
```

Build any board with `make -C firmware/<board> clean all test`. Shared tools (`scripts/bin2uf2.py`, `scripts/gen_vial_def.py`) are board-independent; board host tools live in `scripts/<board>/`.

Code is not yet split into a `common/` library on purpose: each board stays self-contained until the MTKB60BLE passes hardware verification. Extract shared modules (`matrix`, `keymap`, `power_save`, `flash_store`, `vial_hid`, `usb_descriptors`) afterwards.
