RECEIVER ?= logitech
RF24_UNIFYING_PROTOCOL_CONFIRMED ?= 0
RECEIVER_VAL := $(strip $(RECEIVER))

ifneq ($(words $(RECEIVER_VAL)),1)
$(error Invalid RECEIVER='$(RECEIVER)'; expected exactly one word: logitech or old)
endif
ifneq ($(filter $(RECEIVER_VAL),logitech old),$(RECEIVER_VAL))
$(error Invalid RECEIVER='$(RECEIVER)'; expected logitech or old)
endif

ARM_CC := arm-none-eabi-gcc
ARM_SIZE := arm-none-eabi-size
HOST_CC := cc
PYTHON := python3

BUILD_DIR := build
CFG_TAG := rx_$(RECEIVER_VAL)_conf$(RF24_UNIFYING_PROTOCOL_CONFIRMED)
ARM_DIR := $(BUILD_DIR)/arm/$(CFG_TAG)
HOST_BIN := $(BUILD_DIR)/test_rf24
HOST_LOCKED_BIN := $(BUILD_DIR)/test_rf24_locked
HOST_OLD_BIN := $(BUILD_DIR)/test_rf24_old

CORE_COMMON := src/rf24_types.c src/esb_link.c src/rf24_core.c src/rf24_runner.c src/nrf51_hal.c
ifeq ($(RECEIVER_VAL),old)
ARM_BACKEND := src/legacy.c
ARM_RX_FLAG := -DRF24_RECEIVER_OLD=1
else
ARM_BACKEND := src/unifying.c
ARM_RX_FLAG := -DRF24_RECEIVER_OLD=0
endif

ARM_SRCS := $(CORE_COMMON) $(ARM_BACKEND)
ARM_OBJS := $(patsubst src/%.c,$(ARM_DIR)/%.o,$(ARM_SRCS))
ARM_DEPS := $(ARM_OBJS:.o=.d)
HOST_UNIFY_SRCS := $(CORE_COMMON) src/unifying.c
HOST_OLD_SRCS := $(CORE_COMMON) src/legacy.c

SYS_INCLUDES := -isystem ../../third_party/cmsis -isystem ../../third_party/nrf51_s130/mdk
ARM_CFLAGS := -mcpu=cortex-m0 -mthumb -Os -std=c11 -ffunction-sections -fdata-sections -Wall -Wextra -Werror -MMD -MP -DNRF51 $(ARM_RX_FLAG) -DRF24_UNIFYING_PROTOCOL_CONFIRMED=$(RF24_UNIFYING_PROTOCOL_CONFIRMED) -Isrc $(SYS_INCLUDES) $(EXTRA_CFLAGS)
HOST_BASE_CFLAGS := -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -Isrc $(EXTRA_CFLAGS)

.PHONY: all clean test zero-comment-check

all: $(ARM_OBJS)
	$(ARM_SIZE) -t $(ARM_OBJS)

$(ARM_DIR)/%.o: src/%.c Makefile
	@mkdir -p $(dir $@)
	$(ARM_CC) $(ARM_CFLAGS) -c $< -o $@

-include $(ARM_DEPS)

$(HOST_BIN): $(HOST_UNIFY_SRCS) tests/test_rf24.c
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_BASE_CFLAGS) -DRF24_RECEIVER_OLD=0 -DRF24_UNIFYING_PROTOCOL_CONFIRMED=1 $(HOST_UNIFY_SRCS) tests/test_rf24.c -o $@

$(HOST_LOCKED_BIN): $(HOST_UNIFY_SRCS) tests/test_rf24.c
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_BASE_CFLAGS) -DRF24_RECEIVER_OLD=0 -DRF24_UNIFYING_PROTOCOL_CONFIRMED=0 $(HOST_UNIFY_SRCS) tests/test_rf24.c -o $@

$(HOST_OLD_BIN): $(HOST_OLD_SRCS) tests/test_rf24_old.c
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_BASE_CFLAGS) -DRF24_RECEIVER_OLD=1 $(HOST_OLD_SRCS) tests/test_rf24_old.c -o $@

zero-comment-check:
	$(PYTHON) -c "import pathlib, sys; root=pathlib.Path('.'); bad=[str(p) for p in list(root.rglob('*.[ch]'))+[root/'Makefile'] if 'build/' not in p.as_posix() and ((p.name=='Makefile' and chr(35) in p.read_text()) or (p.name!='Makefile' and any(x in p.read_text() for x in ('//','/*','*/'))))]; print('Zero-comment check:', 'PASS' if not bad else 'FAIL '+str(bad)); sys.exit(1 if bad else 0)"

test: zero-comment-check all $(HOST_BIN) $(HOST_LOCKED_BIN) $(HOST_OLD_BIN)
	./$(HOST_BIN)
	./$(HOST_LOCKED_BIN)
	./$(HOST_OLD_BIN)

clean:
	rm -rf $(BUILD_DIR)
