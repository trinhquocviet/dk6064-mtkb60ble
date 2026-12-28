include config.mk
include ../../common/nrf51/radio.mk

HOST_CC := cc
PYTHON := python3
COMMON_STUBS := ../../common/nrf51/tests/stubs

HOST_SRCS := tests/test_nrf51_proto.c $(COMMON_STUBS)/sd_mock.c $(COMMON_SRC)/ble_hid.c $(COMMON_SRC)/uart_proto.c $(COMMON_SRC)/bond_store.c $(COMMON_SRC)/power_off.c $(COMMON_SRC)/policy.c $(COMMON_SRC)/radio_update.c $(COMMON_SRC)/report_fifo.c $(HOST_RF24_SRCS)
HOST_BIN := $(BUILD_DIR)/test_nrf51_proto
HOST_CFLAGS := -std=c11 -DHOST_TEST -Wall -Wextra -Werror -fsanitize=address,undefined -g -Isrc -I$(COMMON_STUBS) -I$(COMMON_SRC) $(HOST_RF24_CFLAGS) $(EXTRA_CFLAGS)

.PHONY: test elf-check

HOST_HDRS := src/board_nrf51.h $(wildcard $(COMMON_SRC)/*.h $(COMMON_STUBS)/*.h ../../common/rf24/src/*.h)

$(HOST_BIN): $(HOST_SRCS) $(HOST_HDRS) Makefile config.mk $(CFG_STAMP)
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) $(HOST_SRCS) -o $@

elf-check: $(BIN) $(FULL_HEX)
	$(PYTHON) -c "import pathlib, struct; b=pathlib.Path('$(BIN)').read_bytes(); sp,rst=struct.unpack_from('<II',b,0); assert len(b)<=0x1FC00 and 0x20002080<sp<=0x20004000 and (sp&3)==0 and 0x1C000<rst<(0x1C000+len(b)) and (rst&1)==1, f'bad nrf51 bin sp={hex(sp)} rst={hex(rst)} len={len(b)}'; print(f'nRF51 ELF/bin check (mtkb60ble): PASS (len={len(b)} B, sp={hex(sp)}, rst={hex(rst)})')"

test: ram-base-check rf24-backend-check elf-check $(HOST_BIN)
	./$(HOST_BIN)
	$(PYTHON) -c "import pathlib, sys; roots=[pathlib.Path('.'), pathlib.Path('../../common/nrf51')]; files=[p for root in roots for p in list(root.rglob('*.[ch]'))+list(root.rglob('*.ld'))]+[pathlib.Path('Makefile'), pathlib.Path('config.mk')]; bad=[str(p) for p in files if 'build/' not in p.as_posix() and ((p.name in ('Makefile','config.mk') and chr(35) in p.read_text()) or (p.name not in ('Makefile','config.mk') and any(x in p.read_text() for x in ('//','/*','*/'))))]; print('Zero-comment check:', 'PASS' if not bad else 'FAIL '+str(bad)); sys.exit(1 if bad else 0)"
