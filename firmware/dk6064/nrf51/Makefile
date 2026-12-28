include config.mk
include ../../common/nrf51/radio.mk

HOST_CC := cc
PYTHON := python3
MDK_DIR := ../../third_party/nrf51_s130/mdk
COMMON_STUBS := ../../common/nrf51/tests/stubs
HOST_CFLAGS := -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -Isrc -I$(COMMON_SRC) $(HOST_RF24_CFLAGS) $(EXTRA_CFLAGS)
HOST_PULSE := $(BUILD_DIR)/test_pulse
HOST_FRAME := $(BUILD_DIR)/test_sleep_frame
HOST_BLE := $(BUILD_DIR)/test_dk6064_nrf51
COMMON_HDRS := $(wildcard $(COMMON_SRC)/*.h)
HOST_BLE_SRCS := tests/test_dk6064_nrf51.c $(COMMON_STUBS)/sd_mock.c $(COMMON_SRC)/ble_hid.c $(COMMON_SRC)/uart_proto.c $(COMMON_SRC)/bond_store.c $(COMMON_SRC)/power_off.c $(COMMON_SRC)/policy.c $(COMMON_SRC)/radio_update.c $(COMMON_SRC)/report_fifo.c $(HOST_RF24_SRCS)
HOST_BLE_HDRS := src/board_nrf51.h $(COMMON_HDRS) $(wildcard $(COMMON_STUBS)/*.h ../../common/rf24/src/*.h)

.PHONY: test elf-check

$(HOST_PULSE): tests/test_pulse.c $(wildcard tests/stubs/*.h) $(COMMON_SRC)/power_off.c $(COMMON_SRC)/policy.c $(COMMON_HDRS) src/board_nrf51.h Makefile config.mk $(CFG_STAMP)
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -Itests/stubs -isystem $(MDK_DIR) tests/test_pulse.c $(COMMON_SRC)/power_off.c $(COMMON_SRC)/policy.c -o $@

$(HOST_FRAME): tests/test_sleep_frame.c $(COMMON_SRC)/uart_proto.c $(COMMON_SRC)/power_off.c $(COMMON_SRC)/policy.c $(COMMON_HDRS) src/board_nrf51.h Makefile config.mk $(CFG_STAMP)
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DHOST_TEST tests/test_sleep_frame.c $(COMMON_SRC)/uart_proto.c $(COMMON_SRC)/power_off.c $(COMMON_SRC)/policy.c -o $@

$(HOST_BLE): $(HOST_BLE_SRCS) $(HOST_BLE_HDRS) Makefile config.mk $(CFG_STAMP)
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -DHOST_TEST -I$(COMMON_STUBS) $(HOST_CFLAGS) $(HOST_BLE_SRCS) -o $@

elf-check: $(BIN) $(FULL_HEX)
	$(PYTHON) -c "import pathlib, struct; b=pathlib.Path('$(BIN)').read_bytes(); sp,rst=struct.unpack_from('<II',b,0); assert len(b)<=0x1FC00 and 0x20002080<sp<=0x20004000 and (sp&3)==0 and 0x1C000<rst<(0x1C000+len(b)) and (rst&1)==1, f'bad nrf51 bin sp={hex(sp)} rst={hex(rst)} len={len(b)}'; print(f'nRF51 ELF/bin check (dk6064): PASS (len={len(b)} B, sp={hex(sp)}, rst={hex(rst)})')"

test: ram-base-check rf24-backend-check elf-check $(HOST_PULSE) $(HOST_FRAME) $(HOST_BLE)
	./$(HOST_PULSE)
	./$(HOST_FRAME)
	./$(HOST_BLE)
	$(PYTHON) -c "import pathlib, sys; roots=[pathlib.Path('.'), pathlib.Path('../../common/nrf51')]; files=[p for root in roots for p in list(root.rglob('*.[ch]'))+list(root.rglob('*.ld'))]+[pathlib.Path('Makefile'), pathlib.Path('config.mk')]; bad=[str(p) for p in files if 'build/' not in p.as_posix() and ((p.name in ('Makefile','config.mk') and chr(35) in p.read_text()) or (p.name not in ('Makefile','config.mk') and any(x in p.read_text() for x in ('//','/*','*/'))))]; print('Zero-comment check:', 'PASS' if not bad else 'FAIL '+str(bad)); sys.exit(1 if bad else 0)"
