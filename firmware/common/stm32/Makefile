include config.mk

ARM_CC := arm-none-eabi-gcc
HOST_CC := cc
PYTHON := python3

BUILD_DIR := build
MOCK_DIR := tests/mock_board
HOST_STUBS := $(MOCK_DIR)/host_stubs
SYS_INCLUDES := -I$(MOCK_DIR) -Isrc -I../../third_party/cmsis -I../../third_party/tinyusb/src
ARM_CFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -Os -std=c11 -ffunction-sections -fdata-sections -Wall -Wextra -Werror -DSTM32F401xC $(SYS_INCLUDES) $(EXTRA_CFLAGS)

ARM_SRCS := $(wildcard src/*.c src/app/*.c src/hal/*.c src/keyboard/*.c src/protocol/*.c)
ARM_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/arm/%.o,$(ARM_SRCS))
ARM_PULSE_SRCS := src/main.c src/hal/rtc_lpm.c src/hal/uart_ble.c src/app/app_output.c
ARM_PULSE_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/arm_pulse/%.o,$(ARM_PULSE_SRCS))
ARM_VIA_SRCS := src/main.c src/protocol/vial_hid.c src/hal/flash_store.c src/app/app_actions.c \
	src/keyboard/keymap.c src/keyboard/keymap_combo.c src/keyboard/keymap_override.c src/keyboard/keymap_taphold.c src/keyboard/keymap_report.c
ARM_VIA_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/arm_via/%.o,$(ARM_VIA_SRCS))

HOST_SRCS := tests/test_common_stm32.c \
	$(MOCK_DIR)/hal/bootloader.c \
	../nrf51/loader/loader_core.c \
	$(wildcard src/app/*.c src/hal/*.c src/keyboard/*.c src/protocol/*.c)
HOST_INCLUDES := -I$(HOST_STUBS) -I$(MOCK_DIR) -Isrc -I../nrf51/loader -I../nrf51/src -I../../third_party/tinyusb/src
HOST_CFLAGS := -std=c11 -DHOST_TEST -Wall -Wextra -Werror -fsanitize=address,undefined -g $(HOST_INCLUDES) $(EXTRA_CFLAGS)

HOST_BIN_LEVEL := $(BUILD_DIR)/test_common_stm32
HOST_BIN_PULSE := $(BUILD_DIR)/test_common_stm32_pulse
HOST_BIN_VIA := $(BUILD_DIR)/test_common_stm32_via

.PHONY: all clean test arm-check zero-comment-check

all: arm-check

arm-check: $(ARM_OBJS) $(ARM_PULSE_OBJS) $(ARM_VIA_OBJS)
	@echo "common/stm32 arm-check: PASS ($(words $(ARM_OBJS)) level + $(words $(ARM_PULSE_OBJS)) pulse + $(words $(ARM_VIA_OBJS)) via objects)"

$(BUILD_DIR)/arm/%.o: src/%.c Makefile config.mk
	@mkdir -p $(dir $@)
	$(ARM_CC) $(ARM_CFLAGS) -DTEST_PULSE_BOARD=0 -DENABLE_VIAL=1 -DENABLE_VIA=0 -c $< -o $@

$(BUILD_DIR)/arm_pulse/%.o: src/%.c Makefile config.mk
	@mkdir -p $(dir $@)
	$(ARM_CC) $(ARM_CFLAGS) -DTEST_PULSE_BOARD=1 -DENABLE_VIAL=1 -DENABLE_VIA=0 -DDEBUG_SYNTH_KEY -c $< -o $@

$(BUILD_DIR)/arm_via/%.o: src/%.c Makefile config.mk
	@mkdir -p $(dir $@)
	$(ARM_CC) $(ARM_CFLAGS) -DTEST_PULSE_BOARD=0 -DENABLE_VIAL=0 -DENABLE_VIA=1 -c $< -o $@

HOST_HDRS := $(wildcard src/*.h src/*/*.h $(MOCK_DIR)/*.h $(MOCK_DIR)/*/*.h)

$(HOST_BIN_LEVEL): $(HOST_SRCS) $(HOST_HDRS) Makefile config.mk
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DTEST_PULSE_BOARD=0 -DENABLE_VIAL=1 -DENABLE_VIA=0 $(HOST_SRCS) -o $@

$(HOST_BIN_PULSE): $(HOST_SRCS) $(HOST_HDRS) Makefile config.mk
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DTEST_PULSE_BOARD=1 -DENABLE_VIAL=1 -DENABLE_VIA=0 -DDEBUG_SYNTH_KEY $(HOST_SRCS) -o $@

$(HOST_BIN_VIA): $(HOST_SRCS) $(HOST_HDRS) Makefile config.mk
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DTEST_PULSE_BOARD=0 -DENABLE_VIAL=0 -DENABLE_VIA=1 $(HOST_SRCS) -o $@

zero-comment-check:
	$(PYTHON) -c "import pathlib, sys; root=pathlib.Path('.'); bad=[str(p) for p in list(root.rglob('*.[ch]'))+[root/'Makefile', root/'config.mk'] if 'build/' not in p.as_posix() and ((p.name in ('Makefile','config.mk') and chr(35) in p.read_text()) or (p.name not in ('Makefile','config.mk') and any(x in p.read_text() for x in ('//','/*','*/'))))]; print('Zero-comment check:', 'PASS' if not bad else 'FAIL '+str(bad)); sys.exit(1 if bad else 0)"

test: zero-comment-check arm-check $(HOST_BIN_LEVEL) $(HOST_BIN_PULSE) $(HOST_BIN_VIA)
	./$(HOST_BIN_LEVEL)
	./$(HOST_BIN_PULSE)
	./$(HOST_BIN_VIA)

clean:
	rm -rf $(BUILD_DIR)
