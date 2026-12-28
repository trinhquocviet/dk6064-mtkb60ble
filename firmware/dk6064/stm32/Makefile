CC := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
OBJDUMP := arm-none-eabi-objdump
SIZE := arm-none-eabi-size
NM := arm-none-eabi-nm
HOST_CC := cc
PYTHON := $(shell if [ -x ../../../.local/test-venv/bin/python ]; then echo ../../../.local/test-venv/bin/python; else echo python3; fi)

COMMON_DIR := ../../common/stm32
include $(COMMON_DIR)/config.mk

BUILD_DIR := build
TARGET := dk6064
ELF := $(BUILD_DIR)/$(TARGET)$(TARGET_SUFFIX).elf
BIN := $(BUILD_DIR)/$(TARGET)$(TARGET_SUFFIX).bin
UF2 := $(BUILD_DIR)/$(TARGET)$(TARGET_SUFFIX).uf2
MAP := $(BUILD_DIR)/$(TARGET)$(TARGET_SUFFIX).map
VIAL_JSON := vial/dk6064.vial.json
VIA_JSON := via/dk6064.via-v3.json
VIAL_DEF_H := src/protocol/vial_def.h
USB_ID_H := src/protocol/usb_id.h

ifneq ($(FW_VERSION),)
FW_VERSION_WORDS := $(subst ., ,$(FW_VERSION))
VERSION_CFLAGS := -DFW_VERSION_MAJOR=$(word 1,$(FW_VERSION_WORDS))U -DFW_VERSION_MINOR=$(word 2,$(FW_VERSION_WORDS))U -DFW_VERSION_PATCH=$(word 3,$(FW_VERSION_WORDS))U
endif

INCLUDES := -Isrc -I$(COMMON_DIR)/src -I../../third_party/cmsis -I../../third_party/tinyusb/src
COMMON_CFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -Os -std=c11 -ffunction-sections -fdata-sections -DSTM32F401xC $(INCLUDES) $(VERSION_CFLAGS) $(CONFIGURATOR_CFLAGS) $(EXTRA_CFLAGS)
APP_CFLAGS := $(COMMON_CFLAGS) -flto -Wall -Wextra -Werror
STARTUP_CFLAGS := $(COMMON_CFLAGS) -fno-lto -Wall -Wextra -Werror
TUSB_CFLAGS := $(COMMON_CFLAGS) -flto -Wall -Wno-error -Wno-unused-parameter
LDFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -Os -flto -Tld/stm32f401rb_tinyuf2.ld -Wl,--gc-sections,-Map=$(MAP) --specs=nano.specs -nostartfiles

STARTUP_SRC := $(COMMON_DIR)/src/startup_stm32f401rb.c
APP_NAMES := main \
	app/app_actions app/app_ctx app/app_hid app/app_nv app/app_output app/app_power_ops app/app_radio \
	hal/adc_batt hal/bootloader hal/clock hal/fault_guard hal/flash_store hal/gpio hal/image_check hal/rtc_lpm hal/uart_ble \
	keyboard/keymap keyboard/keymap_codes keyboard/keymap_combo keyboard/keymap_macro keyboard/keymap_override \
	keyboard/keymap_report keyboard/keymap_tapdance keyboard/keymap_taphold keyboard/led keyboard/matrix keyboard/power_save \
	protocol/ble_bridge protocol/radio_link protocol/usb_descriptors protocol/vial_hid
APP_SRCS := $(addprefix src/,$(addsuffix .c,$(APP_NAMES)))
TUSB_SRCS := ../../third_party/tinyusb/src/tusb.c \
	../../third_party/tinyusb/src/common/tusb_fifo.c \
	../../third_party/tinyusb/src/device/usbd.c \
	../../third_party/tinyusb/src/device/usbd_control.c \
	../../third_party/tinyusb/src/class/hid/hid_device.c \
	../../third_party/tinyusb/src/portable/synopsys/dwc2/dcd_dwc2.c

OBJ_DIR := $(BUILD_DIR)/obj/$(CONFIGURATOR_TAG)
STARTUP_OBJ := $(OBJ_DIR)/startup_stm32f401rb.o
APP_OBJS := $(addprefix $(OBJ_DIR)/,$(addsuffix .o,$(APP_NAMES)))
TUSB_OBJS := $(patsubst ../../third_party/tinyusb/src/%.c,$(BUILD_DIR)/tusb/%.o,$(TUSB_SRCS))
ALL_OBJS := $(STARTUP_OBJ) $(APP_OBJS) $(TUSB_OBJS)

HOST_SRCS := tests/test_board.c src/hal/bootloader.c \
	$(wildcard $(COMMON_DIR)/src/app/*.c $(COMMON_DIR)/src/hal/*.c $(COMMON_DIR)/src/keyboard/*.c $(COMMON_DIR)/src/protocol/*.c)
HOST_BIN := $(BUILD_DIR)/test_board_$(CONFIGURATOR_TAG)
HOST_CFLAGS := -std=c11 -DHOST_TEST -DBUILT_BIN_PATH="\"$(BIN)\"" -Wall -Wextra -Werror -fsanitize=address,undefined -g -I$(COMMON_DIR)/tests/mock_board/host_stubs -Isrc -I$(COMMON_DIR)/src -I../../third_party/tinyusb/src $(VERSION_CFLAGS) $(CONFIGURATOR_CFLAGS) $(EXTRA_CFLAGS)

.PHONY: all clean test vial_def size-modules zero-comment-check elf-check

all: $(UF2)
	$(SIZE) $(ELF)
	$(OBJDUMP) -s -j .isr_vector $(ELF) | head -n 12
	$(NM) -n $(ELF) | grep -E " (Reset_Handler|Default_Handler|g_pfnVectors)$$"
	$(PYTHON) -c "import os, re; m=open('$(MAP)').read(); secs={s:sum(int(h,16) for h in re.findall(rf'^{s}\s+0x[0-9a-f]+\s+(0x[0-9a-f]+)',m,re.M)) for s in ['.isr_vector','.text','.data','.bss']}; b=os.path.getsize('$(BIN)'); print('Map sections:', secs); print(f'Flash payload: {b} / 65536 B ({b/1024:.2f} KB)' + (' [WARN >56KB]' if b>57344 else ''))"
	@echo "Configurator mode: $(CONFIGURATOR_NAME) -> $(UF2)"
	@ls -l $(BIN) $(UF2)

vial_def: $(VIAL_DEF_H)

$(VIAL_DEF_H): $(VIAL_JSON) ../../../scripts/gen_vial_def.py
	$(PYTHON) ../../../scripts/gen_vial_def.py $(VIAL_JSON) $(VIAL_DEF_H) --board dk6064 --uid DCABBAF31D30018F --usb-id-header $(USB_ID_H) --via-json $(VIA_JSON)

$(STARTUP_OBJ): $(STARTUP_SRC) $(VIAL_DEF_H) $(COMMON_DIR)/config.mk
	@mkdir -p $(dir $@)
	$(CC) $(STARTUP_CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.o: src/%.c $(VIAL_DEF_H) $(COMMON_DIR)/config.mk
	@mkdir -p $(dir $@)
	$(CC) $(APP_CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.o: $(COMMON_DIR)/src/%.c $(VIAL_DEF_H) $(COMMON_DIR)/config.mk
	@mkdir -p $(dir $@)
	$(CC) $(APP_CFLAGS) -c $< -o $@

$(BUILD_DIR)/tusb/%.o: ../../third_party/tinyusb/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(TUSB_CFLAGS) -c $< -o $@

$(ELF): $(ALL_OBJS) ld/stm32f401rb_tinyuf2.ld
	$(CC) $(ALL_OBJS) $(LDFLAGS) -o $@

$(BIN): $(ELF) ../../../scripts/stamp_image.py
	$(OBJCOPY) -O binary $< $@
	$(PYTHON) ../../../scripts/stamp_image.py $@

$(UF2): $(BIN) ../../../scripts/bin2uf2.py
	$(PYTHON) ../../../scripts/bin2uf2.py --board dk6064 --sp-last $< $@

HOST_HDRS := src/board.h src/keyboard/keymap_default.h $(wildcard $(COMMON_DIR)/src/*.h $(COMMON_DIR)/src/*/*.h $(COMMON_DIR)/tests/mock_board/host_stubs/*.h)

$(HOST_BIN): $(HOST_SRCS) $(HOST_HDRS) $(VIAL_DEF_H) Makefile $(COMMON_DIR)/config.mk
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) $(HOST_CFLAGS) $(HOST_SRCS) -o $@

zero-comment-check:
	$(PYTHON) -c "import pathlib, sys; root=pathlib.Path('.'); bad=[str(p) for p in list(root.rglob('*.[ch]'))+list(root.rglob('*.ld'))+list(root.rglob('*.py'))+[root/'Makefile'] if 'build/' not in p.as_posix() and ((p.name=='Makefile' and chr(35) in p.read_text()) or (p.suffix=='.py' and any(ln.lstrip().startswith(chr(35)) for ln in p.read_text().splitlines())) or (p.suffix in ('.c','.h','.ld') and any(x in p.read_text() for x in ('//','/*','*/'))))]; print('Zero-comment check:', 'PASS' if not bad else 'FAIL '+str(bad)); sys.exit(1 if bad else 0)"

elf-check: $(UF2)
	$(PYTHON) -c "import pathlib, struct; b=pathlib.Path('$(BIN)').read_bytes(); sp,rst=struct.unpack_from('<II',b,0); assert len(b)<=65536 and sp<=0x2000FFF0 and (sp&3)==0 and 0x08010000<rst<0x08020000 and (rst&1)==1, f'bad bin sp={hex(sp)} rst={hex(rst)} len={len(b)}'; u=pathlib.Path('$(UF2)').read_bytes(); assert len(u)%512==0 and struct.unpack_from('<I',u,28)[0]==0x57755A57; print(f'ELF/UF2 check (dk6064): PASS (len={len(b)} B, sp={hex(sp)}, rst={hex(rst)}, uf2={len(u)//512} blks)')"

test: zero-comment-check elf-check $(HOST_BIN)
	./$(HOST_BIN)
	$(PYTHON) -m pytest tests
	$(PYTHON) -m ruff check ../../../scripts tests
	$(PYTHON) ../../../scripts/check_docs_sync.py --root ../../..

SIZE_OBJ_DIR := $(BUILD_DIR)/size_obj/$(CONFIGURATOR_TAG)
START_SIZE_OBJ := $(SIZE_OBJ_DIR)/startup_stm32f401rb.o
APP_SIZE_OBJS := $(addprefix $(SIZE_OBJ_DIR)/,$(addsuffix .o,$(APP_NAMES)))
TUSB_SIZE_OBJS := $(patsubst ../../third_party/tinyusb/src/%.c,$(BUILD_DIR)/size_obj/tusb/%.o,$(TUSB_SRCS))
ALL_SIZE_OBJS := $(START_SIZE_OBJ) $(APP_SIZE_OBJS) $(TUSB_SIZE_OBJS)
SIZE_APP_CFLAGS := $(COMMON_CFLAGS) -fno-lto -Wall -Wextra -Werror
SIZE_TUSB_CFLAGS := $(COMMON_CFLAGS) -fno-lto -Wall -Wno-error -Wno-unused-parameter

$(START_SIZE_OBJ): $(STARTUP_SRC) $(VIAL_DEF_H) $(COMMON_DIR)/config.mk
	@mkdir -p $(dir $@)
	$(CC) $(STARTUP_CFLAGS) -c $< -o $@

$(SIZE_OBJ_DIR)/%.o: src/%.c $(VIAL_DEF_H) $(COMMON_DIR)/config.mk
	@mkdir -p $(dir $@)
	$(CC) $(SIZE_APP_CFLAGS) -c $< -o $@

$(SIZE_OBJ_DIR)/%.o: $(COMMON_DIR)/src/%.c $(VIAL_DEF_H) $(COMMON_DIR)/config.mk
	@mkdir -p $(dir $@)
	$(CC) $(SIZE_APP_CFLAGS) -c $< -o $@

$(BUILD_DIR)/size_obj/tusb/%.o: ../../third_party/tinyusb/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(SIZE_TUSB_CFLAGS) -c $< -o $@

size-modules: $(ALL_SIZE_OBJS)
	$(SIZE) $(ALL_SIZE_OBJS)
	$(PYTHON) -c "import subprocess, sys; lines=subprocess.check_output(['$(SIZE)']+sys.argv[1:],text=True).splitlines()[1:]; cats={'Startup+Safety':0,'TinyUSB+desc':0,'HAL':0,'Core Keyboard':0,'Vial/VIA':0,'BLE Bridge':0,'Main':0}; [cats.__setitem__(k,cats[k]+int(p[0])+int(p[1])) for l in lines for p in [l.split()] for f in [p[-1]] for k in [('TinyUSB+desc' if ('/tusb/' in f or 'usb_descriptors.o' in f) else 'Startup+Safety' if any(x in f for x in ('startup_','image_check.o','fault_guard.o','bootloader.o')) else 'HAL' if '/hal/' in f else 'Core Keyboard' if '/keyboard/' in f else 'Vial/VIA' if 'vial_hid.o' in f else 'BLE Bridge' if 'ble_bridge.o' in f else 'Main')]]; print('Module flash (text+data, -fno-lto):', cats, 'total=', sum(cats.values()))" $(ALL_SIZE_OBJS)

clean:
	rm -rf $(BUILD_DIR) $(VIAL_DEF_H) $(USB_ID_H)
