# Build: nix develop --command make   (from firmware/)
CROSS  ?= arm-none-eabi-
CC      = $(CROSS)gcc
CXX     = $(CROSS)g++
AR      = $(CROSS)ar
OBJCOPY = $(CROSS)objcopy
SIZE    = $(CROSS)size
CFLAGS  = -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard -Os -g \
          -ffreestanding -fno-builtin -nostdlib -ffunction-sections -fdata-sections \
          -Wall -Wextra -Werror -Iinclude -Idrivers
LDFLAGS = -nostdlib -Wl,--gc-sections -Wl,--no-warn-rwx-segments
TP      = third_party
include version.mk
VER_PARTS := $(subst ., ,$(VERSION))
ifneq ($(words $(VER_PARTS)),3)
$(error version.mk: VERSION must be MAJOR.MINOR.PATCH, got "$(VERSION)")
endif
VERFLAGS = -DFW_VERSION=\"$(VERSION)\" -DFW_VER_MAJOR=$(word 1,$(VER_PARTS)) -DFW_VER_MINOR=$(word 2,$(VER_PARTS)) \
           -DFW_VER_PATCH=$(word 3,$(VER_PARTS)) -DFW_BUILD=$(BUILD)u
CPU     = -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard
DSPINC  = -Idsp -I$(TP)/CMSIS-DSP/Include -I$(TP)/CMSIS-DSP/PrivateInclude -I$(TP)/CMSIS-Core/Include \
          -I$(TP)/DaisySP/Source -I$(TP)/DaisySP/Source/Utility
DSPFLAGS = $(CPU) -O2 -g -ffunction-sections -fdata-sections -fno-math-errno -DARM_MATH_LOOPUNROLL $(DSPINC)
CXXFLAGS = $(DSPFLAGS) -std=c++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit \
           -Wall -Wextra -Werror
CMSIS_SRC = $(addprefix $(TP)/CMSIS-DSP/Source/FilteringFunctions/, arm_fir_interpolate_f32.c \
            arm_fir_interpolate_init_f32.c arm_fir_decimate_f32.c arm_fir_decimate_init_f32.c \
            arm_biquad_cascade_df2T_f32.c arm_biquad_cascade_df2T_init_f32.c)
DSP_OBJ = $(OUT)/dsp/os_dsp.o $(OUT)/dsp/tuner.o $(OUT)/dsp/looper.o $(OUT)/dsp/drums.o $(OUT)/dsp/nam_a2.o $(OUT)/dsp/ir_conv.o $(OUT)/dsp/nam_light.o $(OUT)/dsp/dcblock.o \
          $(patsubst $(TP)/CMSIS-DSP/Source/FilteringFunctions/%.c,$(OUT)/dsp/%.o,$(CMSIS_SRC))
OUT     = build

APPS    = v0-lights v1-display v2-meters v3-passthrough v4-volume v5-drive v6-usb v7-ui
DRIVERS = $(patsubst drivers/%.c,$(OUT)/drivers/%.o,$(wildcard drivers/*.c)) $(OUT)/drivers/ui.o $(OUT)/drivers/tuner_ui.o
COMMON  = apps/common/startup.c apps/common/mini_libc.c

all: $(OUT)/selector.bin $(foreach a,$(APPS),$(OUT)/$(a).bin)

# make print-CXXFLAGS: a variable's value (tools/osfx.py builds effects with the firmware's flags)
print-%:
	@echo '$($*)'

# The SDK effects next to the firmware's own, for tests/sdk_cost.py (not part of the firmware)
$(OUT)/sdk_bench.elf: sdk/bench/sdk_bench.cpp sdk/bench/sdk_bench.ld $(wildcard sdk/os/*.h sdk/effects/*.h) dsp/fx_types.h dsp/od_fx.h \
                      $(patsubst $(TP)/CMSIS-DSP/Source/FilteringFunctions/%.c,$(OUT)/dsp/%.o,$(CMSIS_SRC))
	@mkdir -p $(OUT)
	$(CC) $(CPU) -O2 -c apps/common/mini_libc.c -o $(OUT)/sdk_bench_libc.o
	$(CXX) $(CXXFLAGS) -nostdlib -Wl,--no-warn-rwx-segments -T sdk/bench/sdk_bench.ld \
	    sdk/bench/sdk_bench.cpp $(OUT)/sdk_bench_libc.o $(filter %.o,$^) -lgcc -o $@

$(OUT)/selector.elf: selector/selector.c selector/tramp.S selector/selector.ld include/rt.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(LDFLAGS) -T selector/selector.ld -Wl,-Map=$(OUT)/selector.map selector/selector.c selector/tramp.S -o $@
	$(SIZE) $@

# Drivers go in an archive: an app links a driver (and its strong IRQ handlers) only if it uses it.
$(OUT)/drivers/%.o: drivers/%.c $(wildcard drivers/*.h include/*.h)
	@mkdir -p $(OUT)/drivers
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/drivers/ui.o: ui/ui.c ui/ui.h drivers/lcd.h
	@mkdir -p $(OUT)/drivers
	$(CC) $(CFLAGS) -Iui -c $< -o $@

$(OUT)/drivers/tuner_ui.o: ui/tuner_ui.c ui/ui.h drivers/lcd.h
	@mkdir -p $(OUT)/drivers
	$(CC) $(CFLAGS) -Iui -c $< -o $@

$(OUT)/libdrivers.a: $(DRIVERS)
	rm -f $@
	$(AR) rcs $@ $^

# DSP (C++, CMSIS-DSP, DaisySP) in its own archive. Vendored code builds without -Werror.
$(OUT)/dsp/nam_a2.o: dsp/nam_a2.cpp dsp/nam_a2.h
	@mkdir -p $(OUT)/dsp
	$(CXX) $(CXXFLAGS) -O3 -c $< -o $@
$(OUT)/dsp/ir_conv.o: dsp/ir_conv.cpp dsp/ir_conv.h dsp/pconv.h
	@mkdir -p $(OUT)/dsp
	$(CXX) $(CXXFLAGS) -O3 -c $< -o $@
$(OUT)/dsp/nam_light.o: dsp/nam_light.cpp dsp/nam_light.h dsp/pconv.h dsp/nam_a2.h
	@mkdir -p $(OUT)/dsp
	$(CXX) $(CXXFLAGS) -O3 -c $< -o $@
$(OUT)/dsp/os_dsp.o: dsp/os_dsp.cpp dsp/os_dsp.h dsp/os4_fir.h dsp/os_math.h dsp/nam_a2.h dsp/nam_light.h dsp/ir_conv.h dsp/os_fx.h dsp/od_fx.h dsp/eq_design.h dsp/fx_types.h
	@mkdir -p $(OUT)/dsp
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(OUT)/dsp/looper.o: dsp/looper.c dsp/looper.h
	@mkdir -p $(OUT)/dsp
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/dsp/drums.o: dsp/drums.c dsp/drums.h
	@mkdir -p $(OUT)/dsp
	$(CC) $(CFLAGS) -O3 -c $< -o $@
$(OUT)/dsp/tuner.o: dsp/tuner.cpp dsp/tuner.h
	@mkdir -p $(OUT)/dsp
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(OUT)/dsp/dcblock.o: $(TP)/DaisySP/Source/Utility/dcblock.cpp
	@mkdir -p $(OUT)/dsp
	$(CXX) $(DSPFLAGS) -std=c++17 -fno-exceptions -fno-rtti -c $< -o $@
$(OUT)/dsp/%.o: $(TP)/CMSIS-DSP/Source/FilteringFunctions/%.c
	@mkdir -p $(OUT)/dsp
	$(CC) $(DSPFLAGS) -c $< -o $@
# USB: TinyUSB device stack (MIT) + our board glue. TinyUSB REQUIRES -fno-strict-aliasing (its own
# build sets it): without it GCC dropped every queued event in tud_task_ext (v6..v6f: setups
# received, never answered).
TUSB    = $(TP)/tinyusb/src
USBINC  = -Iusb -I$(TUSB) -I$(TP)/CMSIS-Core/Include
USB_SRC = $(TUSB)/tusb.c $(TUSB)/common/tusb_fifo.c $(TUSB)/device/usbd.c \
          $(TUSB)/class/cdc/cdc_device.c $(TUSB)/class/audio/audio_device.c $(TUSB)/class/midi/midi_device.c \
          $(TUSB)/portable/chipidea/ci_hs/dcd_ci_hs.c
# usb_descriptors.c lives in each USB app's own directory: TinyUSB only references the descriptor
# callbacks weakly, so from inside an archive they would silently not be linked (v6/v6b bug).
USB_OBJ = $(patsubst $(TP)/%.c,$(OUT)/usb/%.o,$(USB_SRC)) $(OUT)/usb/usb_board.o $(OUT)/usb/usb_audio.o
$(OUT)/usb/%.o: $(TP)/%.c usb/tusb_config.h usb/fsl_device_registers.h
	@mkdir -p $(dir $@)
	$(CC) $(CPU) -Os -g -ffunction-sections -fdata-sections -fno-strict-aliasing $(USBINC) -Iinclude -c $< -o $@
$(OUT)/usb/%.o: usb/%.c usb/tusb_config.h usb/fsl_device_registers.h usb/usb_board.h usb/usb_audio.h include/rt.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(USBINC) -c $< -o $@
$(OUT)/libusb.a: $(USB_OBJ)
	rm -f $@
	$(AR) rcs $@ $^

$(OUT)/libdsp.a: $(DSP_OBJ)
	rm -f $@
	$(AR) rcs $@ $^

USB_REQ = -Wl,--require-defined=tud_descriptor_device_cb -Wl,--require-defined=tud_descriptor_configuration_cb \
          -Wl,--require-defined=tud_descriptor_string_cb
.SECONDEXPANSION:
$(OUT)/%.elf: $$(if $$(filter v7-ui,$$*),$(OUT)/fxpack.o) $$(wildcard apps/$$*/*.c apps/$$*/*.h) ui/ui.h dsp/eq_design.h dsp/os_math.h dsp/os_dsp.h dsp/tuner.h dsp/drums.h dsp/looper.h drivers/presets.h drivers/slots.h drivers/flash.h $(COMMON) apps/common/app.ld include/rt.h version.mk $(OUT)/libdrivers.a $(OUT)/libdsp.a $(OUT)/libusb.a
	@mkdir -p $(OUT)
	@mkdir -p $(OUT)/apps/$*
	@# (v74: the app's own sources as objects, so app.ld can find apps/v7-ui/main.o's read-only data by name)
	for f in $(wildcard apps/$*/*.c); do \
	    $(CC) $(CFLAGS) $(VERFLAGS) -Idsp -Iusb -Iui -I$(TUSB) -I$(TP)/CMSIS-Core/Include -c $$f -o $(OUT)/apps/$*/$$(basename $$f .c).o || exit 1; \
	done
	$(CC) $(CFLAGS) $(VERFLAGS) -Idsp -Iusb -Iui -I$(TUSB) -I$(TP)/CMSIS-Core/Include $(LDFLAGS) -T apps/common/app.ld -Wl,-Map=$(OUT)/$*.map \
	    $(if $(wildcard apps/$*/usb_descriptors.c),$(USB_REQ)) \
	    $(COMMON) $(patsubst apps/$*/%.c,$(OUT)/apps/$*/%.o,$(wildcard apps/$*/*.c)) $(if $(filter v7-ui,$*),$(OUT)/fxpack.o) \
	    $(OUT)/libusb.a $(OUT)/libdsp.a $(OUT)/libdrivers.a -lgcc -o $@
	$(SIZE) $@

# v75: the firmware's own effect types as modules, packed into the resource area (tools/fxmods.py; drivers/fxmods.c)
FXMOD_DEPS = ../tools/fxmods.py ../tools/osfx.py dsp/modules/engine.cpp dsp/fx_engine.h dsp/fx_types.h dsp/od_fx.h \
             dsp/os_fx.h dsp/os_math.h dsp/os4_fir.h dsp/eq_design.h sdk/os/osfx_abi.h sdk/module/module.ld
$(OUT)/fxpack.S: $(FXMOD_DEPS)
	@mkdir -p $(OUT)
	env -u CXX -u CC python3 -I ../tools/fxmods.py $(OUT)   # (its measuring program is for this computer)
$(OUT)/fxpack.o: $(OUT)/fxpack.S
	$(CC) $(CPU) -c $< -o $@

$(OUT)/%.bin: $(OUT)/%.elf
	$(OBJCOPY) -O binary -R .res $< $@
	$(OBJCOPY) -O binary -j .res $< $(OUT)/$*-res.bin   # v48: the fonts (flash 0x60080000; mkupdate solo writes both)

clean:
	rm -rf $(OUT)
.PHONY: all clean
.PRECIOUS: $(OUT)/%.elf
