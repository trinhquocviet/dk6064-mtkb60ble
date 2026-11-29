TARGET    := mtkb60ble
BUILD_DIR := build

CC      := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
OBJDUMP := arm-none-eabi-objdump
SIZE    := arm-none-eabi-size
HOST_CC := cc

LDSCRIPT := ld/stm32f401rb_plum_uf2.ld

# Shared (board-independent) third-party libs and scripts
THIRD_PARTY := ../third_party
SCRIPTS     := ../../scripts

# Board identity
VIAL_JSON := vial/mtkb60ble.vial.json
VIAL_UID  := 6cd9a65ae8a37a8c

GIT_HASH       := $(shell git rev-parse --short=8 HEAD 2>/dev/null || echo 0)
GIT_DIRTY      := $(shell git status --porcelain 2>/dev/null | grep -q . && echo 1 || echo 0)
FW_TAG         ?=
VERSION_CFLAGS := $(shell python3 -I $(SCRIPTS)/parse_version_tag.py --board $(TARGET) --tag "$(FW_TAG)" --mode cflags)

APP_SRCS := \
	src/startup_stm32f401rb.c \
	src/main.c \
	src/hal/gpio.c \
	src/hal/clock.c \
	src/hal/uart_ble.c \
	src/hal/rtc_lpm.c \
	src/hal/flash_store.c \
	src/hal/bootloader.c \
	src/hal/adc_batt.c \
	src/hal/image_check.c \
	src/hal/fault_guard.c \
	src/keyboard/matrix.c \
	src/keyboard/keymap.c \
	src/keyboard/led.c \
	src/keyboard/power_save.c \
	src/protocol/ble_bridge.c \
	src/protocol/usb_descriptors.c \
	src/protocol/vial_hid.c

TUSB_SRCS := \
	$(THIRD_PARTY)/tinyusb/src/tusb.c \
	$(THIRD_PARTY)/tinyusb/src/common/tusb_fifo.c \
	$(THIRD_PARTY)/tinyusb/src/device/usbd.c \
	$(THIRD_PARTY)/tinyusb/src/device/usbd_control.c \
	$(THIRD_PARTY)/tinyusb/src/class/hid/hid_device.c \
	$(THIRD_PARTY)/tinyusb/src/portable/synopsys/dwc2/dcd_dwc2.c

INCLUDES := \
	-Isrc \
	-I$(THIRD_PARTY)/cmsis \
	-I$(THIRD_PARTY)/tinyusb/src

COMMON_FLAGS := \
	-mcpu=cortex-m4 \
	-mthumb \
	-mfloat-abi=soft \
	-ffunction-sections \
	-fdata-sections \
	-Os \
	-g3 \
	-DSTM32F401xC \
	-DCFG_TUSB_MCU=OPT_MCU_STM32F4 \
	-DCFG_TUSB_OS=OPT_OS_NONE \
	-DHSE_VALUE=16000000UL \
	-DFW_GIT_HASH=0x$(GIT_HASH)UL \
	-DFW_GIT_DIRTY=$(GIT_DIRTY)U \
	$(VERSION_CFLAGS) \
	$(INCLUDES)

APP_CFLAGS  := $(COMMON_FLAGS) -std=c11 -Wall -Wextra -Werror -Wno-unused-function
TUSB_CFLAGS := $(COMMON_FLAGS) -std=c11 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare

LDFLAGS := \
	-mcpu=cortex-m4 \
	-mthumb \
	-mfloat-abi=soft \
	-T$(LDSCRIPT) \
	-nostartfiles \
	-Wl,--gc-sections \
	-Wl,-Map=$(BUILD_DIR)/$(TARGET).map

APP_OBJS  := $(patsubst %.c,$(BUILD_DIR)/%.o,$(APP_SRCS))
TUSB_OBJS := $(patsubst $(THIRD_PARTY)/%.c,$(BUILD_DIR)/third_party/%.o,$(TUSB_SRCS))
OBJS      := $(APP_OBJS) $(TUSB_OBJS)

.PHONY: all clean test

all: $(BUILD_DIR)/$(TARGET).uf2

$(BUILD_DIR)/third_party/%.o: $(THIRD_PARTY)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(TUSB_CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(APP_CFLAGS) -c $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJS) $(LDSCRIPT)
	$(CC) $(OBJS) $(LDFLAGS) -o $@
	$(SIZE) $@

# App must stay inside Sector 4 (64 KB): PlumBootloader's skip-identical + lazy-erase logic can
# silently corrupt the start of Sector 5 (docs/mtkb60ble/flashing.md, safety nets).
APP_MAX_SIZE := 0x10000

$(BUILD_DIR)/$(TARGET).bin: $(BUILD_DIR)/$(TARGET).elf $(SCRIPTS)/stamp_image.py
	$(OBJCOPY) -O binary $< $@
	python3 -I $(SCRIPTS)/stamp_image.py $@ --max-size $(APP_MAX_SIZE)

$(BUILD_DIR)/$(TARGET).uf2: $(BUILD_DIR)/$(TARGET).bin $(SCRIPTS)/bin2uf2.py
	python3 -I $(SCRIPTS)/bin2uf2.py $< $@ --family 0xABCDF401 --max-size $(APP_MAX_SIZE) --sp-max 0x2000FBF0

# Vial JSON source of truth -> generated header
src/protocol/vial_def.h: $(VIAL_JSON) $(SCRIPTS)/gen_vial_def.py Makefile
	python3 -I $(SCRIPTS)/gen_vial_def.py $(VIAL_JSON) $@ --uid $(VIAL_UID)

$(BUILD_DIR)/src/protocol/vial_hid.o: src/protocol/vial_def.h src/version.h
$(BUILD_DIR)/src/protocol/usb_descriptors.o: src/version.h

test: src/protocol/vial_def.h
	@mkdir -p $(BUILD_DIR)
	python3 -I tests/test_vial_json.py
	python3 -I $(SCRIPTS)/test_via_probe.py
	python3 -I tests/test_image_stamp.py $(BUILD_DIR)/stamp_sample.bin
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DHOST_TEST \
		-DFW_GIT_HASH=0x$(GIT_HASH)UL -DFW_GIT_DIRTY=$(GIT_DIRTY)U $(VERSION_CFLAGS) \
		-Isrc \
		tests/test_firmware.c \
		src/hal/flash_store.c \
		src/hal/adc_batt.c \
		src/hal/image_check.c \
		src/hal/fault_guard.c \
		src/hal/rtc_lpm.c \
		src/keyboard/matrix.c \
		src/keyboard/keymap.c \
		src/keyboard/led.c \
		src/keyboard/power_save.c \
		src/protocol/ble_bridge.c \
		src/protocol/vial_hid.c \
		-o $(BUILD_DIR)/test_firmware
	./$(BUILD_DIR)/test_firmware $(BUILD_DIR)/stamp_sample.bin

clean:
	rm -rf $(BUILD_DIR)
