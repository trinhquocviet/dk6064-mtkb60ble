ARM_CC := arm-none-eabi-gcc
HOST_CC := cc
PYTHON := python3

BUILD_DIR := build
MOCK_BOARD := tests/mock_board
HOST_STUBS := tests/stubs
RF24_DIR := ../rf24/src
SYS_INCLUDES := -isystem ../../third_party/cmsis -isystem ../../third_party/nrf51_s130/mdk -isystem ../../third_party/nrf51_s130/s130
ARM_COMMON_CFLAGS := -mcpu=cortex-m0 -mthumb -Os -std=c11 -ffunction-sections -fdata-sections -Wall -Wextra -Werror -DNRF51 -DS130 -I$(MOCK_BOARD) -Isrc $(SYS_INCLUDES) $(EXTRA_CFLAGS)

ARM_BLE_SRCS := $(wildcard src/*.c)
ARM_BLE_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/arm_ble/%.o,$(ARM_BLE_SRCS))
ARM_RF24_SRCS := $(RF24_DIR)/rf24_types.c $(RF24_DIR)/esb_link.c $(RF24_DIR)/unifying.c $(RF24_DIR)/rf24_core.c $(RF24_DIR)/nrf51_hal.c $(RF24_DIR)/rf24_runner.c
ARM_RF24_OBJS := $(patsubst $(RF24_DIR)/%.c,$(BUILD_DIR)/arm_rf24/%.o,$(ARM_RF24_SRCS))
ARM_BLE24_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/arm_ble24/%.o,$(ARM_BLE_SRCS))

HOST_BASE_SRCS := tests/test_common_nrf51.c $(HOST_STUBS)/sd_mock.c \
	src/ble_hid.c src/bond_store.c src/policy.c src/power_off.c src/radio_update.c src/report_fifo.c src/uart_proto.c
HOST_RF24_COMMON := $(RF24_DIR)/rf24_types.c $(RF24_DIR)/esb_link.c $(RF24_DIR)/rf24_core.c $(RF24_DIR)/nrf51_hal.c $(RF24_DIR)/rf24_runner.c
HOST_CFLAGS := -std=c11 -DHOST_TEST -Wall -Wextra -Werror -fsanitize=address,undefined -g -I$(MOCK_BOARD) -I$(HOST_STUBS) -Isrc $(EXTRA_CFLAGS)

BIN_BLE := $(BUILD_DIR)/test_common_nrf51_ble
BIN_RF24 := $(BUILD_DIR)/test_common_nrf51_rf24
BIN_OLD := $(BUILD_DIR)/test_common_nrf51_old
BIN_LOADER := $(BUILD_DIR)/test_loader
LOADER_SRCS := $(wildcard loader/*.c)
ARM_LOADER_OBJS := $(patsubst loader/%.c,$(BUILD_DIR)/arm_loader/%.o,$(LOADER_SRCS))

.PHONY: all clean test arm-check ram-base-check zero-comment-check

all: ram-base-check arm-check

ram-base-check:
	@ld_base=$$(sed -n 's/.*RAM (rwx) *: *ORIGIN = *\(0x[0-9A-Fa-f]*\).*/\1/p' ld/nrf51822_s130_v2.ld); hdr_base=$$(sed -n 's/.*define APP_RAM_BASE_ADDR *\(0x[0-9A-Fa-f]*\)UL.*/\1/p' src/nrf51_common.h); test -n "$$ld_base" && test "$$ld_base" = "$$hdr_base" || { echo "RAM base mismatch: ld=$$ld_base header=$$hdr_base"; exit 1; }; echo "RAM base check: PASS ($$ld_base)"

arm-check: $(ARM_LOADER_OBJS) $(ARM_BLE_OBJS) $(ARM_BLE24_OBJS) $(ARM_RF24_OBJS)
	@echo "common/nrf51 arm-check: PASS ($(words $(ARM_BLE_OBJS)) BLE + $(words $(ARM_BLE24_OBJS)) BLE24 + $(words $(ARM_RF24_OBJS)) RF24 objects)"

$(BUILD_DIR)/arm_loader/%.o: loader/%.c $(wildcard loader/*.h src/*.h) Makefile
	@mkdir -p $(dir $@)
	$(ARM_CC) $(ARM_COMMON_CFLAGS) -Iloader -c $< -o $@

$(BUILD_DIR)/arm_ble/%.o: src/%.c Makefile
	@mkdir -p $(dir $@)
	$(ARM_CC) $(ARM_COMMON_CFLAGS) -DENABLE_RF24=0 -c $< -o $@

$(BUILD_DIR)/arm_ble24/%.o: src/%.c Makefile
	@mkdir -p $(dir $@)
	$(ARM_CC) $(ARM_COMMON_CFLAGS) -DENABLE_RF24=1 -DRF24_RECEIVER_OLD=0 -DRF24_UNIFYING_PROTOCOL_CONFIRMED=1 -I$(RF24_DIR) -c $< -o $@

$(BUILD_DIR)/arm_rf24/%.o: $(RF24_DIR)/%.c Makefile
	@mkdir -p $(dir $@)
	$(ARM_CC) $(ARM_COMMON_CFLAGS) -DENABLE_RF24=1 -DRF24_RECEIVER_OLD=0 -DRF24_UNIFYING_PROTOCOL_CONFIRMED=1 -I$(RF24_DIR) -c $< -o $@

HOST_HDRS := $(wildcard src/*.h $(MOCK_BOARD)/*.h $(HOST_STUBS)/*.h)
RF24_HDRS := $(wildcard $(RF24_DIR)/*.h)

$(BIN_BLE): $(HOST_BASE_SRCS) $(HOST_HDRS) Makefile
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DENABLE_RF24=0 -DRF24_RECEIVER_OLD=0 -DTEST_WK_PULSE=0 -DTEST_NRF_LED=1 $(HOST_BASE_SRCS) -o $@

$(BIN_RF24): $(HOST_BASE_SRCS) $(HOST_RF24_COMMON) $(RF24_DIR)/unifying.c $(HOST_HDRS) $(RF24_HDRS) Makefile
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DENABLE_RF24=1 -DRF24_RECEIVER_OLD=0 -DRF24_UNIFYING_PROTOCOL_CONFIRMED=1 -DTEST_WK_PULSE=1 -DTEST_NRF_LED=0 -I$(RF24_DIR) $(HOST_BASE_SRCS) $(HOST_RF24_COMMON) $(RF24_DIR)/unifying.c -o $@

$(BIN_OLD): $(HOST_BASE_SRCS) $(HOST_RF24_COMMON) $(RF24_DIR)/legacy.c $(HOST_HDRS) $(RF24_HDRS) Makefile
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DENABLE_RF24=1 -DRF24_RECEIVER_OLD=1 -DRF24_UNIFYING_PROTOCOL_CONFIRMED=0 -DTEST_WK_PULSE=0 -DTEST_NRF_LED=1 -I$(RF24_DIR) $(HOST_BASE_SRCS) $(HOST_RF24_COMMON) $(RF24_DIR)/legacy.c -o $@

$(BIN_LOADER): tests/test_loader.c loader/loader_core.c loader/loader_core.h src/radio_image.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -Isrc -Iloader tests/test_loader.c loader/loader_core.c -o $@

zero-comment-check:
	$(PYTHON) -c "import pathlib, sys; root=pathlib.Path('.'); bad=[str(p) for p in list(root.rglob('*.[ch]'))+list(root.rglob('*.ld'))+list(root.rglob('*.mk'))+[root/'Makefile'] if 'build/' not in p.as_posix() and ((p.name=='Makefile' or p.suffix=='.mk') and chr(35) in p.read_text() or p.suffix in ('.c','.h','.ld') and any(x in p.read_text() for x in ('//','/*','*/')))]; print('Zero-comment check:', 'PASS' if not bad else 'FAIL '+str(bad)); sys.exit(1 if bad else 0)"

test: zero-comment-check ram-base-check arm-check $(BIN_LOADER) $(BIN_BLE) $(BIN_RF24) $(BIN_OLD)
	./$(BIN_LOADER)
	./$(BIN_BLE)
	./$(BIN_RF24)
	./$(BIN_OLD)

clean:
	rm -rf $(BUILD_DIR)
