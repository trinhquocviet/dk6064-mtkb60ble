ENABLE_RF24 ?= 0
RF24_UNIFYING_PROTOCOL_CONFIRMED ?= 0

RECEIVER_VAL := $(strip $(RECEIVER))
ifneq ($(words $(RECEIVER_VAL)),1)
$(error Invalid RECEIVER='$(RECEIVER)'; expected exactly one word: logitech or old)
endif
ifneq ($(filter $(RECEIVER_VAL),logitech old),$(RECEIVER_VAL))
$(error Invalid RECEIVER='$(RECEIVER)'; expected logitech or old)
endif

CC := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
OBJDUMP := arm-none-eabi-objdump
SIZE := arm-none-eabi-size
NM := arm-none-eabi-nm

BUILD_DIR := build
CFG_KEY := $(RECEIVER_VAL):$(ENABLE_RF24):$(RF24_UNIFYING_PROTOCOL_CONFIRMED)
CFG_TAG := rx_$(RECEIVER_VAL)_rf$(ENABLE_RF24)_conf$(RF24_UNIFYING_PROTOCOL_CONFIRMED)
OBJ_DIR := $(BUILD_DIR)/obj/$(CFG_TAG)
CFG_STAMP := $(BUILD_DIR)/.active_cfg
_CFG_UPDATE := $(shell mkdir -p $(BUILD_DIR) && if [ ! -f $(CFG_STAMP) ] || [ "$$(cat $(CFG_STAMP) 2>/dev/null)" != "$(CFG_KEY)" ]; then printf '%s' "$(CFG_KEY)" > $(CFG_STAMP); fi)
TARGET := nrf51_ble
ELF := $(BUILD_DIR)/$(TARGET).elf
BIN := $(BUILD_DIR)/$(TARGET).bin
MAP := $(BUILD_DIR)/$(TARGET).map
LOADER_ELF := $(BUILD_DIR)/nrf51_loader.elf
LOADER_BIN := $(BUILD_DIR)/nrf51_loader.bin
UPDATE_BIN := $(BUILD_DIR)/nrf51_radio.upd
FULL_HEX := $(BUILD_DIR)/nrf51_full.hex

RF24_DIR := ../../common/rf24/src
ifeq ($(ENABLE_RF24),1)
ifeq ($(RECEIVER_VAL),logitech)
RF24_BACKEND_SRC := $(RF24_DIR)/unifying.c
RF24_RX_CFLAGS := -DRF24_RECEIVER_OLD=0
else
RF24_BACKEND_SRC := $(RF24_DIR)/legacy.c
RF24_RX_CFLAGS := -DRF24_RECEIVER_OLD=1
endif
RF24_SRCS := $(RF24_DIR)/rf24_types.c $(RF24_DIR)/esb_link.c $(RF24_BACKEND_SRC) $(RF24_DIR)/rf24_core.c $(RF24_DIR)/nrf51_hal.c $(RF24_DIR)/rf24_runner.c
RF24_OBJS := $(patsubst $(RF24_DIR)/%.c,$(OBJ_DIR)/rf24/%.o,$(RF24_SRCS))
RF24_CFLAGS := -DENABLE_RF24=1 $(RF24_RX_CFLAGS) -DRF24_UNIFYING_PROTOCOL_CONFIRMED=$(RF24_UNIFYING_PROTOCOL_CONFIRMED) -I$(RF24_DIR)
HOST_RF24_SRCS := $(RF24_DIR)/rf24_types.c $(RF24_DIR)/esb_link.c $(RF24_BACKEND_SRC) $(RF24_DIR)/rf24_core.c $(RF24_DIR)/nrf51_hal.c $(RF24_DIR)/rf24_runner.c
HOST_RF24_CFLAGS := -DENABLE_RF24=1 $(RF24_RX_CFLAGS) -DRF24_UNIFYING_PROTOCOL_CONFIRMED=$(RF24_UNIFYING_PROTOCOL_CONFIRMED) -I$(RF24_DIR)
else
RF24_OBJS :=
RF24_CFLAGS := -DENABLE_RF24=0
HOST_RF24_SRCS :=
HOST_RF24_CFLAGS := -DENABLE_RF24=0
endif

COMMON_DIR := ../../common/nrf51
COMMON_SRC := $(COMMON_DIR)/src
COMMON_LD := $(COMMON_DIR)/ld/nrf51822_s130_v2.ld

SYS_INCLUDES := -isystem ../../third_party/cmsis \
	-isystem ../../third_party/nrf51_s130/mdk \
	-isystem ../../third_party/nrf51_s130/s130
COMMON_CFLAGS := -mcpu=cortex-m0 -mthumb -Os -std=c11 -ffunction-sections -fdata-sections -DNRF51 -DS130 -Isrc -I$(COMMON_SRC) $(RF24_CFLAGS) $(SYS_INCLUDES) $(EXTRA_CFLAGS)
APP_CFLAGS := $(COMMON_CFLAGS) -MMD -MP -flto -Wall -Wextra -Werror
STARTUP_CFLAGS := $(COMMON_CFLAGS) -MMD -MP -fno-lto -Wall -Wextra -Werror
LDFLAGS := -mcpu=cortex-m0 -mthumb -Os -flto -T$(COMMON_LD) -Wl,--gc-sections,-Map=$(MAP) --specs=nano.specs -nostartfiles

STARTUP_SRC := $(COMMON_SRC)/startup_nrf51822.c
APP_SRCS := $(COMMON_SRC)/ble_hid.c $(COMMON_SRC)/bond_store.c $(COMMON_SRC)/main.c $(COMMON_SRC)/policy.c $(COMMON_SRC)/power_off.c $(COMMON_SRC)/radio_update.c $(COMMON_SRC)/report_fifo.c $(COMMON_SRC)/uart_proto.c

STARTUP_OBJ := $(OBJ_DIR)/startup_nrf51822.o
APP_OBJS := $(patsubst $(COMMON_SRC)/%.c,$(OBJ_DIR)/%.o,$(APP_SRCS))
LOADER_DIR := $(COMMON_DIR)/loader
LOADER_LD := $(COMMON_DIR)/ld/nrf51822_loader.ld
LOADER_SRCS := $(LOADER_DIR)/loader_main.c $(LOADER_DIR)/loader_core.c $(LOADER_DIR)/loader_startup.c
LOADER_HDRS := $(LOADER_DIR)/loader_core.h $(COMMON_SRC)/radio_image.h $(COMMON_SRC)/nrf51_common.h src/board_nrf51.h
LOADER_CFLAGS := -mcpu=cortex-m0 -mthumb -Os -std=gnu11 -ffreestanding -ffunction-sections -fdata-sections -DNRF51 -DS130 -Isrc -I$(COMMON_SRC) -I$(LOADER_DIR) $(SYS_INCLUDES) -Wall -Wextra -Werror
LOADER_LDFLAGS := -T$(LOADER_LD) -Wl,--gc-sections --specs=nano.specs -nostartfiles

ALL_OBJS := $(STARTUP_OBJ) $(APP_OBJS) $(RF24_OBJS)
ALL_DEPS := $(ALL_OBJS:.o=.d)

.PHONY: all clean ram-base-check rf24-backend-check

.DEFAULT_GOAL := all

rf24-backend-check: $(ELF)
ifeq ($(ENABLE_RF24),1)
ifeq ($(RECEIVER_VAL),logitech)
	@if $(NM) $(ELF) | grep -qE " (legacy_|unifying_build_plain)"; then echo "RF24 backend check FAIL: unexpected unencrypted legacy symbol in logitech build"; exit 1; fi
	@$(OBJDUMP) -d $(ELF) | awk '/<hal_aes128_ecb>:/{f=1;next} f&&/^$$/{exit} f' > $(BUILD_DIR)/aes_ecb.dis; mc=$$(grep -c "<memcpy>" $(BUILD_DIR)/aes_ecb.dis); db=$$(grep -c "dmb" $(BUILD_DIR)/aes_ecb.dis); if [ "$$mc" -lt 3 ] || [ "$$db" -lt 2 ]; then echo "RF24 backend check FAIL: hal_aes128_ecb has $$mc memcpy calls and $$db dmb (need >=3 and >=2)"; exit 1; fi
	@echo "RF24 backend check (logitech): PASS"
else
	@if $(NM) $(ELF) | grep -qE " (unifying_|hal_aes128_ecb|hal_random_bytes)"; then echo "RF24 backend check FAIL: unexpected unifying/key symbol in old build"; exit 1; fi
	@echo "RF24 backend check (old): PASS"
endif
endif

ram-base-check:
	@ld_base=$$(sed -n 's/.*RAM (rwx) *: *ORIGIN = *\(0x[0-9A-Fa-f]*\).*/\1/p' $(COMMON_LD)); hdr_base=$$(sed -n 's/.*define APP_RAM_BASE_ADDR *\(0x[0-9A-Fa-f]*\)UL.*/\1/p' $(COMMON_SRC)/nrf51_common.h); test -n "$$ld_base" && test "$$ld_base" = "$$hdr_base" || { echo "RAM base mismatch: ld=$$ld_base header=$$hdr_base"; exit 1; }; echo "RAM base check: PASS ($$ld_base)"

all: ram-base-check rf24-backend-check $(BIN) $(FULL_HEX)
	$(SIZE) $(ELF)
	$(OBJDUMP) -s -j .isr_vector $(ELF) | head -n 12
	$(NM) -n $(ELF) | grep -E " (Reset_Handler|HardFault_Handler|Default_Handler|g_pfnVectors|_ebss|_estack)$$"
	@ls -l $(BIN) $(UPDATE_BIN) $(FULL_HEX)

$(STARTUP_OBJ): $(STARTUP_SRC) Makefile config.mk $(COMMON_DIR)/radio.mk
	@mkdir -p $(dir $@)
	$(CC) $(STARTUP_CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.o: $(COMMON_SRC)/%.c Makefile config.mk $(COMMON_DIR)/radio.mk
	@mkdir -p $(dir $@)
	$(CC) $(APP_CFLAGS) -c $< -o $@

$(OBJ_DIR)/rf24/%.o: $(RF24_DIR)/%.c Makefile config.mk $(COMMON_DIR)/radio.mk
	@mkdir -p $(dir $@)
	$(CC) $(APP_CFLAGS) -c $< -o $@

$(CFG_STAMP):
	@mkdir -p $(BUILD_DIR)
	@rm -f $(BUILD_DIR)/.cfg_*
	@printf '%s' "$(CFG_KEY)" > $@

$(ELF): $(ALL_OBJS) $(COMMON_LD) $(CFG_STAMP)
	$(CC) $(ALL_OBJS) $(LDFLAGS) -o $@

-include $(wildcard $(ALL_DEPS))

$(BIN): $(ELF)
	$(OBJCOPY) -O binary $< $@

$(LOADER_ELF): $(LOADER_SRCS) $(LOADER_HDRS) $(LOADER_LD) Makefile config.mk $(COMMON_DIR)/radio.mk
	@mkdir -p $(dir $@)
	$(CC) $(LOADER_CFLAGS) $(LOADER_SRCS) $(LOADER_LDFLAGS) -o $@

$(LOADER_BIN): $(LOADER_ELF)
	$(OBJCOPY) -O binary $< $@

$(UPDATE_BIN): $(FULL_HEX)

$(FULL_HEX): $(LOADER_BIN) $(BIN) src/board_nrf51.h ../../../scripts/radio_image.py
	python3 ../../../scripts/radio_image.py --loader $(LOADER_BIN) --app $(BIN) --board-header src/board_nrf51.h --update $(UPDATE_BIN) --hex $(FULL_HEX)

clean:
	rm -rf $(BUILD_DIR)
