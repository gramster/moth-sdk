# SPDX-License-Identifier: MIT
# moth-sdk: libplay, an unofficial SDK for the Polyend Play.
#
#   make libplay            libplay/libplay.a
#   make test               every host test (no hardware)
#   make selftest-image     the board selftest (.ppf)
#   make sim                hello_play in the host simulator
#
# Apps outside this repo include libplay/app.mk (see apps/README.md).

LIBPLAY_DIR := .
LPB         := build
include libplay/app.mk
include libplay/boards/imx/app_sources.mk

FLASH_PYTHON ?= $(PYTHON)

# ---- play-sim (host UI simulator) ----
include sim/sim.mk
SIM_APP_CFLAGS :=
$(eval $(call SIM_APP,hello_play,apps/hello_play/main.c))
$(eval $(call SIM_APP,selftest,apps/selftest/main.c))
SIM_APPS := $(SIM_B)/hello_play $(SIM_B)/selftest
sim: $(SIM_B)/hello_play $(SIM_B)/sd.img
	$(SIM_B)/hello_play --name hello_play --sd $(SIM_B)/sd.img $(SIM_ARGS)
sim-test: $(SIM_APPS)
	$(PYTHON) sim/simtest.py --root . --lp .
sim-golden: $(SIM_APPS)
	$(PYTHON) sim/simtest.py --root . --lp . --update
# Rebuild and restart the simulator on every save (SIM_WATCH=<app>).
SIM_WATCH ?= hello_play
sim-watch:
	$(PYTHON) sim/watch.py $(SIM_WATCH) . $(SIM_ARGS)

# The forced-corruption proof needs the bt8xxemu backend (it has the RAM_G
# corruption hook).  The rasteriser is not part of this test.
ifeq ($(SIM_EVE),bt8xxemu)
$(eval $(call SIM_APP,upload_crc,sim/test_upload_crc.c))
$(eval $(call SIM_APP,font_bind,sim/font_bind_test.c))
sim-upload-test: $(SIM_B)/upload_crc
	$(SIM_B)/upload_crc --headless --script sim/upload_crc.txt
sim-font-bind: $(SIM_B)/font_bind
	$(SIM_B)/font_bind --headless --script sim/font_bind.txt --shots build/sim/shots/font_bind
else
sim-upload-test:
	@echo "sim-upload-test needs SIM_EVE=bt8xxemu"; exit 2
sim-font-bind:
	@echo "sim-font-bind needs SIM_EVE=bt8xxemu"; exit 2
endif

all: libplay hello selftest

libplay: libplay/libplay.a
libplay/libplay.a: $(LP_OBJ)
	@mkdir -p $(dir $@)
	$(AR) rcs $@ $^

# ---------------------------------------------------------------- apps ----
define LP_APP
build/$(1)/main.o: apps/$(2)/main.c
	@mkdir -p $$(dir $$@)
	$$(CC) $$(CFLAGS) $(4) -c $$< -o $$@
build/$(1).elf: $(3) build/$(1)/main.o
	$$(CC) $$^ $$(LP_LINK) $(5) -Wl,-Map=build/$(1).map -o $$@
	$$(SIZE) $$@
build/$(1).bin: build/$(1).elf
	$$(OBJCOPY) -O binary --gap-fill 0xFF $$< $$@
endef

SELFTEST_EXTRA := build/libplay/src/hal_audio.o \
                  build/libplay/src/audio_out_core.o \
                  build/libplay/src/hal_encoder.o build/libplay/src/hal_leds.o \
                  build/libplay/src/hal_touch.o build/libplay/src/fat32.o \
                  build/libplay/src/midi.o build/libplay/src/hal_midi_uart.o \
                  build/libplay/src/hal_timer.o
SELFTEST_OBJ := $(filter-out build/libplay/src/hal_usb.o,$(LP_BASE_OBJ)) \
                $(SELFTEST_EXTRA) $(LP_USBMIDI_OBJ)

$(eval $(call LP_APP,hello,hello_play,$(LP_OBJ),,$(LP_LD_PLAY)))
$(eval $(call LP_APP,hello_midi,hello_play,$(LP_MIDI_OBJ),,$(LP_LD_PLAY)))
$(eval $(call LP_APP,selftest,selftest,$(SELFTEST_OBJ),,$(LP_LD_VIDEO)))

AUDIO_SINE_OBJ := $(LP_BASE_OBJ) build/libplay/src/hal_audio.o \
                  build/libplay/src/audio_out_core.o build/libplay/src/hal_timer.o
$(eval $(call LP_APP,audio_sine,audio_sine,$(AUDIO_SINE_OBJ),,$(LP_LD_VIDEO)))

hello: build/hello.bin
hello-midi: build/hello_midi.bin
selftest: build/selftest.bin
audio-sine: build/audio_sine.bin

hello-image: hello
	$(call LP_IMAGE,build/hello.bin,hello)
selftest-image: selftest
	$(call LP_IMAGE,build/selftest.bin,selftest)
audio-sine-image: audio-sine
	$(call LP_IMAGE,build/audio_sine.bin,audio_sine)
images: hello-image selftest-image audio-sine-image

# --------------------------------------------------------------- fonts ----
ui-fonts:
	$(PYTHON) tools/eve_font.py assets/fonts/ArchivoBlack-Regular.ttf 28 0x00050000 assets/fonts/archivo28.eve
	$(PYTHON) tools/eve_font.py assets/fonts/ArchivoBlack-Regular.ttf 18 0x0005B000 assets/fonts/archivo18.eve
	$(PYTHON) tools/eve_font.py assets/fonts/SpaceMono-Regular.ttf 16 0x00060000 assets/fonts/space16.eve
	$(PYTHON) tools/eve_font.py assets/fonts/SpaceMono-Regular.ttf 12 0x00064000 assets/fonts/space12.eve
	$(PYTHON) tools/eve_font.py assets/fonts/SpaceMono-Regular.ttf 10 0x00068000 assets/fonts/space10.eve
	$(PYTHON) tools/eve_font.py assets/fonts/ArchivoBlack-Regular.ttf 48 0x000A4000 assets/fonts/archivo48_digits.eve --digits
	$(PYTHON) tools/kanji_atlas.py assets/fonts/DelaGothicOne-Regular.ttf assets/fonts/kanji128.l8
font-test:
	$(PYTHON) tools/eve_font_check.py

# ---------------------------------------------------------- host tests ----
HOST := $(HOSTCC) -std=gnu11 -O2 -Wall -Wextra -Werror -Ilibplay/include
define HOST_TEST
build/$(1): $(2)
	@mkdir -p $$(dir $$@)
	$$(HOST) $(2) -o $$@ -lm
$(1): build/$(1)
	./build/$(1)
endef
$(eval $(call HOST_TEST,midi-test,tests/midi/test_midi.c libplay/src/midi.c))
$(eval $(call HOST_TEST,midi-sync-test,tests/midi/test_sync.c libplay/src/midi_sync_core.c))
$(eval $(call HOST_TEST,audio-out-test,tests/audio/test_output.c libplay/src/audio_out_core.c))
$(eval $(call HOST_TEST,sgtl5000-test,tests/audio/test_sgtl5000.c libplay/src/hal_sgtl5000.c))
$(eval $(call HOST_TEST,sample-wav-test,tests/sample/test_sample.c libplay/src/sample_wav.c))
$(eval $(call HOST_TEST,fw-image-k66-test,tests/test_fw_image_k66.c libplay/src/fw_image_k66.c))
build/fw-update-unavailable-rt: tests/test_hal_fw_update_unavailable.c libplay/src/hal_fw_update.c libplay/include/hal_fw_update.h
	@mkdir -p $(dir $@)
	$(HOST) -DLIBPLAY_BOARD_RT tests/test_hal_fw_update_unavailable.c libplay/src/hal_fw_update.c -o $@
build/fw-update-unavailable-plus: tests/test_hal_fw_update_unavailable.c libplay/src/hal_fw_update.c libplay/include/hal_fw_update.h
	@mkdir -p $(dir $@)
	$(HOST) -DLIBPLAY_BOARD_PLUS tests/test_hal_fw_update_unavailable.c libplay/src/hal_fw_update.c -o $@
fw-update-unavailable-test: build/fw-update-unavailable-rt build/fw-update-unavailable-plus
	./build/fw-update-unavailable-rt
	./build/fw-update-unavailable-plus
build/board-test-k66: tests/test_board.c libplay/src/hal_board.c libplay/include/hal_board.h
	@mkdir -p $(dir $@)
	$(HOST) tests/test_board.c libplay/src/hal_board.c -o $@
build/board-test-rt: tests/test_board.c libplay/src/hal_board.c libplay/include/hal_board.h libplay/boards/imx/app_sources.mk
	@mkdir -p $(dir $@)
	$(HOST) $(LP_IMX_RT_CFLAGS) -DHAL_EXPECTED_APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) tests/test_board.c libplay/src/hal_board.c -o $@
build/board-test-plus: tests/test_board.c libplay/src/hal_board.c libplay/include/hal_board.h libplay/boards/imx/app_sources.mk
	@mkdir -p $(dir $@)
	$(HOST) $(LP_IMX_PLUS_CFLAGS) -DHAL_EXPECTED_APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) tests/test_board.c libplay/src/hal_board.c -o $@
board-test: build/board-test-k66 build/board-test-rt build/board-test-plus
	@./build/board-test-k66
	@./build/board-test-rt
	@./build/board-test-plus

$(eval $(call HOST_TEST,encoder-test,tests/encoder/test_encoder.c libplay/src/encoder_core.c))
$(eval $(call HOST_TEST,knob-test,tests/knobs/test_knobs.c libplay/src/hal_knobs_map.c))
$(eval $(call HOST_TEST,knob15-test,tests/knobs/test_knobs15.c libplay/src/hal_knobs15.c libplay/src/hal_knobs_map.c libplay/src/encoder_core.c))
$(eval $(call HOST_TEST,touch-test,tests/touch/test_touch.c libplay/src/hal_touch.c libplay/src/hal_knobs_map.c))
$(eval $(call HOST_TEST,led-test,tests/leds/test_leds.c libplay/src/hal_leds.c libplay/src/hal_keypad_map.c))
build/keypad-partial-test: tests/keypad/test_imx_partial.c libplay/boards/imx/hal_keypad_imx.c libplay/include/hal_keypad.h
	@mkdir -p $(dir $@)
	$(HOST) -DLIBPLAY_BOARD_PLUS tests/keypad/test_imx_partial.c libplay/boards/imx/hal_keypad_imx.c -o $@
build/imx-i2c-test: tests/keypad/test_imx_i2c.c libplay/boards/imx/hal_i2c_imx.c
	mkdir -p build
	$(HOST) -DLIBPLAY_BOARD_RT $< -o $@
keypad-partial-test: build/keypad-partial-test build/imx-i2c-test
	./build/keypad-partial-test
	./build/imx-i2c-test
.PHONY: keypad-partial-test
build/led-test-rt: tests/leds/test_leds.c libplay/src/hal_leds.c libplay/include/hal_leds.h
	@mkdir -p $(dir $@)
	$(HOST) -DLIBPLAY_BOARD_RT $< libplay/src/hal_leds.c -o $@
led-test-rt: build/led-test-rt
	./build/led-test-rt
build/led-test-plus: tests/leds/test_leds.c libplay/src/hal_leds.c libplay/include/hal_leds.h
	@mkdir -p $(dir $@)
	$(HOST) -DLIBPLAY_BOARD_PLUS $< libplay/src/hal_leds.c -o $@
led-test-plus: build/led-test-plus
	./build/led-test-plus
build/led-frame-imx-test: tests/leds/test_led_frame_imx.c libplay/boards/imx/hal_led_frame_imx.c libplay/include/hal_led_frame_imx.h
	@mkdir -p $(dir $@)
	$(HOST) $< libplay/boards/imx/hal_led_frame_imx.c -o $@
led-frame-imx-test: build/led-frame-imx-test
	./build/led-frame-imx-test
build/custom-font-test: tests/ui/test_custom_font.c libplay/src/hal_ui_font.c
	@mkdir -p $(dir $@)
	$(HOST) $^ -o $@
custom-font-test: build/custom-font-test
	./build/custom-font-test

build/ui-test: tests/ui/test_ui.c libplay/src/hal_ui.c
	@mkdir -p $(dir $@)
	$(HOST) $^ -o $@
ui-test: build/ui-test
	./build/ui-test

# Card images (64 MiB each) are made here and deleted after each test.
FAT32_TMP ?= build/test-images
build/fat32-test: tests/fat32/test_fat32.c libplay/src/fat32.c
	@mkdir -p $(dir $@)
	$(HOST) $^ -o $@
build/fat32-stream-test: tests/fat32/test_stream.c libplay/src/fat32.c
	@mkdir -p $(dir $@)
	$(HOST) $^ -o $@
build/sd-io-test: tests/fat32/test_sd_io.c libplay/src/sd_io.c libplay/src/fat32.c
	@mkdir -p $(dir $@)
	$(HOST) $^ -o $@
build/fat32-atomic-test: tests/fat32/test_atomic.c libplay/src/fat32.c
	@mkdir -p $(dir $@)
	$(HOST) $^ -o $@
fat32-test: build/fat32-test
	@mkdir -p $(FAT32_TMP)
	$(PYTHON) tests/fat32/mkimage.py $(FAT32_TMP)/fat32_test.img
	./build/fat32-test $(FAT32_TMP)/fat32_test.img
	$(PYTHON) tests/fat32/verify.py $(FAT32_TMP)/fat32_test.img
	rm -f $(FAT32_TMP)/fat32_test.img
fat32-stream-test: build/fat32-stream-test
	@mkdir -p $(FAT32_TMP)
	$(PYTHON) tests/fat32/mkimage.py $(FAT32_TMP)/fat32_stream.img
	./build/fat32-stream-test $(FAT32_TMP)/fat32_stream.img
	rm -f $(FAT32_TMP)/fat32_stream.img
sd-io-test: build/sd-io-test
	@mkdir -p $(FAT32_TMP)
	$(PYTHON) tests/fat32/mkimage.py $(FAT32_TMP)/fat32_sdio.img
	./build/sd-io-test $(FAT32_TMP)/fat32_sdio.img
	rm -f $(FAT32_TMP)/fat32_sdio.img
fat32-atomic-test: build/fat32-atomic-test
	@mkdir -p $(FAT32_TMP)
	$(PYTHON) tests/fat32/mkimage.py $(FAT32_TMP)/fat32_atomic.img
	./build/fat32-atomic-test $(FAT32_TMP)/fat32_atomic.img
	$(PYTHON) tests/fat32/verify_atomic.py $(FAT32_TMP)/fat32_atomic.img
	rm -f $(FAT32_TMP)/fat32_atomic.img

build/fat32-layout-test: tests/fat32/test_layout.c libplay/src/fat32.c
	@mkdir -p $(dir $@)
	$(HOST) $^ -o $@
fat32-layout-test: build/fat32-layout-test
	@mkdir -p $(FAT32_TMP)/layouts
	$(PYTHON) tests/fat32/mklayouts.py $(FAT32_TMP)/layouts
	./build/fat32-layout-test $(FAT32_TMP)/layouts/mbr0b.img 0
	./build/fat32-layout-test $(FAT32_TMP)/layouts/mbr0c.img 0
	./build/fat32-layout-test $(FAT32_TMP)/layouts/super.img 0
	./build/fat32-layout-test $(FAT32_TMP)/layouts/gpt.img 1
	./build/fat32-layout-test $(FAT32_TMP)/layouts/exfat.img 1
	./build/fat32-layout-test $(FAT32_TMP)/layouts/fat16.img 1
	rm -rf $(FAT32_TMP)/layouts

build/imx-time-rate-test: tests/test_time_rate.c libplay/boards/imx/hal_time_rate.h
	@mkdir -p $(dir $@)
	$(HOST) $< -o $@

.PHONY: imx-time-rate-test
imx-time-rate-test: build/imx-time-rate-test
	./build/imx-time-rate-test

build/imx-core-clock-test: tests/test_core_clock_imx.c libplay/boards/imx/hal_core_clock_imx.h
	@mkdir -p $(dir $@)
	$(HOST) $< -o $@

.PHONY: imx-core-clock-test
imx-core-clock-test: build/imx-core-clock-test
	./build/imx-core-clock-test

test: board-test imx-core-clock-test imx-time-rate-test midi-test midi-sync-test audio-out-test sgtl5000-test sample-wav-test fw-image-k66-test m7-image-test fat32-stream-test sd-io-test encoder-test knob-test knob15-test touch-test led-test keypad-partial-test led-test-rt led-test-plus led-frame-imx-test ui-test \
      custom-font-test fat32-test fat32-atomic-test fat32-layout-test flash-test screenshot-test font-test

flash-test:
	$(PYTHON) tests/flash/test_flash.py

m7-image-test:
	$(PYTHON) tests/flash/test_m7_image.py

screenshot-test:
	$(PYTHON) tools/play_screenshot.py --selftest

# ------------------------------------------------------------- flash ----
# Only the application window is written; tools/play_flash.py refuses raw
# binaries, multi-region PPFs and images without a libplay build stamp.
IMG ?=
flash:
	@test -n "$(IMG)" || { echo "usage: make flash IMG=<app|file.ppf> [DRY=1]"; exit 2; }
	$(FLASH_PYTHON) tools/play_flash.py "$(IMG)" $(if $(DRY),--dry-run) $(if $(DUMP),--dump "$(DUMP)") --results auto
flash-dry:
	@test -n "$(IMG)" || { echo "usage: make flash-dry IMG=<app|file.ppf>"; exit 2; }
	$(FLASH_PYTHON) tools/play_flash.py "$(IMG)" --dry-run
flash-verify:
	@test -n "$(IMG)" || { echo "usage: make flash-verify IMG=<app|file.ppf>"; exit 2; }
	$(FLASH_PYTHON) tools/play_flash.py "$(IMG)" --verify-only $(if $(DUMP),--dump "$(DUMP)") --results auto
flash-permissions:
	# 70-: must sort before systemd's 73-seat-late.rules, which applies the
	# uaccess tag to the logged-in user.
	sudo install -m 0644 tools/70-play.rules /etc/udev/rules.d/70-play.rules
	sudo udevadm control --reload-rules
	sudo udevadm trigger

clean:
	rm -rf build libplay/libplay.a

.PHONY: all libplay hello hello-midi selftest audio-sine \
        hello-image selftest-image audio-sine-image images \
        ui-fonts font-test midi-test encoder-test knob-test knob15-test touch-test \
        led-test led-test-rt led-test-plus led-frame-imx-test ui-test custom-font-test fat32-test fat32-atomic-test fat32-layout-test flash-test m7-image-test screenshot-test test clean \
        sim sim-test sim-golden sim-watch sim-upload-test sim-font-bind flash flash-dry flash-verify flash-permissions

# Emulator-only Cortex-M7 startup probes. These do not use the K66 drivers.
IMX_CROSS ?= $(CROSS)
IMX_CC := $(IMX_CROSS)gcc
IMX_OBJCOPY := $(IMX_CROSS)objcopy
IMX_FLAGS := $(LP_IMX_CPUFLAGS) \
             -Os -ffreestanding -fno-builtin -Wall -Wextra -Werror \
             -Ilibplay/include
build/probe-rt.elf: libplay/boards/imx/startup.S libplay/boards/imx/probe.c \
                    libplay/boards/imx/probe.ld libplay/src/hal_board.c
	@mkdir -p build
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $< libplay/boards/imx/probe.c \
		libplay/src/hal_board.c -lgcc -o $@
build/probe-plus.elf: libplay/boards/imx/startup.S libplay/boards/imx/probe.c \
                      libplay/boards/imx/probe.ld libplay/src/hal_board.c
	@mkdir -p build
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $< libplay/boards/imx/probe.c \
		libplay/src/hal_board.c -lgcc -o $@
build/probe-%.bin: build/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
board-probes: build/probe-rt.bin build/probe-plus.bin
.PHONY: board-probes

PLAYEMU_QEMU ?= ../playemu/.qemu-src/build/qemu-system-arm

IMX_USB_SRC := libplay/boards/imx/startup.S \
               libplay/boards/imx/usb_probe.c \
               libplay/boards/imx/hal_cache_imx.c \
               libplay/boards/imx/hal_usb_imx.c \
               libplay/boards/imx/hal_time_imx.c \
               libplay/src/midi.c
build/usb-probes/probe-rt.elf build/usb-probes/probe-plus.elf: IMX_FLAGS += -DLIBPLAY_USB_PROBE_DELAY
build/usb-probes/probe-rt.elf: $(IMX_USB_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_USB_SRC) -lc -lgcc -o $@
build/usb-probes/probe-plus.elf: $(IMX_USB_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_USB_SRC) -lc -lgcc -o $@
build/usb-probes/probe-%.bin: build/usb-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
usb-probes: build/usb-probes/probe-rt.bin build/usb-probes/probe-plus.bin
.PHONY: usb-probes
usb-probes-emulator-test: usb-probes
	$(PYTHON) tools/check_usb_probes.py --qemu $(PLAYEMU_QEMU)
.PHONY: usb-probes-emulator-test
board-probes-emulator-test: board-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_board_probes.py --qemu $(PLAYEMU_QEMU)
.PHONY: board-probes-emulator-test

# Emulator-only LPI2C/TCA8418 probe: checks both Play RT and Play+ buses.
IMX_KEYPAD_SRC := libplay/boards/imx/startup.S \
                  libplay/boards/imx/keypad_probe.c \
                  libplay/boards/imx/hal_i2c_imx.c \
                  libplay/boards/imx/hal_keypad_imx.c \
                  libplay/boards/imx/hal_keypad_irq_imx.c \
                  libplay/boards/imx/hal_exception_imx.c \
                  libplay/boards/imx/hal_deadline_imx.c \
                  libplay/boards/imx/hal_keypad_reset_imx.c \
                  libplay/boards/imx/hal_encoder_imx.c \
                  libplay/src/hal_board.c libplay/src/hal_keypad_map.c
build/keypad-probe-rt.elf: $(IMX_KEYPAD_SRC) libplay/boards/imx/probe.ld
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_KEYPAD_SRC) -lgcc -o $@
build/keypad-probe-plus.elf: $(IMX_KEYPAD_SRC) libplay/boards/imx/probe.ld
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_KEYPAD_SRC) -lgcc -o $@
build/keypad-probe-%.bin: build/keypad-probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -j .data -O binary --gap-fill 0xFF $< $@
keypad-probes: build/keypad-probe-rt.bin build/keypad-probe-plus.bin
.PHONY: keypad-probes
keypad-probes-emulator-test: keypad-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_keypad_probes.py --qemu $(PLAYEMU_QEMU)
.PHONY: keypad-probes-emulator-test

# GPT1 crystal reference and DWT core-rate probe for both i.MX boards.
IMX_TIME_SRC := libplay/boards/imx/startup.S \
                libplay/boards/imx/time_probe.c \
                libplay/boards/imx/hal_cpu_imx.c \
                libplay/boards/imx/hal_deadline_imx.c \
                libplay/boards/imx/hal_time_imx.c libplay/src/hal_board.c
build/time-probes/probe-rt.elf: $(IMX_TIME_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_TIME_SRC) -lgcc -o $@
build/time-probes/probe-plus.elf: $(IMX_TIME_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_TIME_SRC) -lgcc -o $@
build/time-probes/probe-%.bin: build/time-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
time-probes: build/time-probes/probe-rt.bin build/time-probes/probe-plus.bin
.PHONY: time-probes
time-probes-emulator-test: time-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_board_probes.py --qemu $(PLAYEMU_QEMU) \
		--images build/time-probes --extra 600
.PHONY: time-probes-emulator-test

# Verify the early PLL2/PFD2/SEMC clock contract before external RAM setup.
IMX_CLOCK_SRC := libplay/boards/imx/startup.S \
                 libplay/boards/imx/clock_probe.c \
                 libplay/boards/imx/hal_clock_imx.c libplay/src/hal_board.c
build/clock-probes/probe-rt.elf: $(IMX_CLOCK_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_CLOCK_SRC) -lgcc -o $@
build/clock-probes/probe-plus.elf: $(IMX_CLOCK_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_CLOCK_SRC) -lgcc -o $@
build/clock-probes/probe-%.bin: build/clock-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
clock-probes: build/clock-probes/probe-rt.bin build/clock-probes/probe-plus.bin
.PHONY: clock-probes
clock-probes-emulator-test: clock-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_board_probes.py --qemu $(PLAYEMU_QEMU) \
		--images build/clock-probes --extra 1129073441
.PHONY: clock-probes-emulator-test

# M7 vector-table/SysTick check using the measured core rate.
IMX_SYSTICK_SRC := libplay/boards/imx/startup.S \
                   libplay/boards/imx/systick_probe.c \
                   libplay/boards/imx/hal_time_imx.c \
                   libplay/boards/imx/hal_systick_imx.c \
                   libplay/boards/imx/hal_irq_cost_imx.c \
                   libplay/src/hal_board.c
build/systick-probes/probe-rt.elf: $(IMX_SYSTICK_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_SYSTICK_SRC) -lgcc -o $@
build/systick-probes/probe-plus.elf: $(IMX_SYSTICK_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_SYSTICK_SRC) -lgcc -o $@
build/systick-probes/probe-%.bin: build/systick-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
systick-probes: build/systick-probes/probe-rt.bin build/systick-probes/probe-plus.bin
.PHONY: systick-probes
systick-probes-emulator-test: systick-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_board_probes.py --qemu $(PLAYEMU_QEMU) \
		--images build/systick-probes --extra 1398362964
.PHONY: systick-probes-emulator-test

# One indexed LED transfer using the stock-format encoder and LPSPI4/eDMA.
IMX_LED_SRC := libplay/boards/imx/startup.S \
               libplay/boards/imx/led_probe.c \
               libplay/boards/imx/hal_clock_imx.c \
               libplay/boards/imx/hal_ws2812_imx.c \
               libplay/boards/imx/hal_led_frame_imx.c \
               libplay/src/hal_leds.c libplay/src/hal_board.c
build/led-probes/probe-rt.elf: $(IMX_LED_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_LED_SRC) -lgcc -o $@
build/led-probes/probe-plus.elf: $(IMX_LED_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_LED_SRC) -lgcc -o $@
build/led-probes/probe-%.bin: build/led-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -j .data -O binary --gap-fill 0xFF $< $@
led-probes: build/led-probes/probe-rt.bin build/led-probes/probe-plus.bin
.PHONY: led-probes
led-probes-emulator-test: led-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_led_probes.py --qemu $(PLAYEMU_QEMU)
.PHONY: led-probes-emulator-test

# FT81x ID and display-list swap over the shared M7 LPSPI clock root.
IMX_EVE_SRC := libplay/boards/imx/startup.S \
               libplay/boards/imx/eve_probe.c \
               libplay/boards/imx/hal_clock_imx.c \
               libplay/boards/imx/hal_eve_bus_imx.c \
               libplay/boards/imx/hal_display_imx.c \
               libplay/boards/imx/hal_time_imx.c \
               libplay/src/hal_eve_cmd.c \
               libplay/src/hal_ui.c \
               libplay/boards/imx/hal_ws2812_imx.c \
               libplay/boards/imx/hal_led_frame_imx.c libplay/src/hal_board.c
build/eve-probes/probe-rt.elf: $(IMX_EVE_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) -ffunction-sections -fdata-sections $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_EVE_SRC) -lgcc -o $@
build/eve-probes/probe-plus.elf: $(IMX_EVE_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) -ffunction-sections -fdata-sections $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_EVE_SRC) -lgcc -o $@
build/eve-probes/probe-%.bin: build/eve-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -j .data -O binary --gap-fill 0xFF $< $@
eve-probes: build/eve-probes/probe-rt.bin build/eve-probes/probe-plus.bin
.PHONY: eve-probes
eve-probes-emulator-test: eve-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_eve_probes.py --qemu $(PLAYEMU_QEMU)
.PHONY: eve-probes-emulator-test

# Writable M7 exception vectors and board-mapped IRQ priorities.
IMX_EXCEPTION_SRC := libplay/boards/imx/startup.S \
                     libplay/boards/imx/exception_probe.c \
                     libplay/boards/imx/hal_exception_imx.c \
                     libplay/boards/imx/hal_irq_priority_imx.c \
                     libplay/src/hal_board.c
build/exception-probes/probe-rt.elf: $(IMX_EXCEPTION_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_EXCEPTION_SRC) -lgcc -o $@
build/exception-probes/probe-plus.elf: $(IMX_EXCEPTION_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_EXCEPTION_SRC) -lgcc -o $@
build/exception-probes/probe-%.bin: build/exception-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
exception-probes: build/exception-probes/probe-rt.bin build/exception-probes/probe-plus.bin
.PHONY: exception-probes
exception-probes-emulator-test: exception-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_board_probes.py --qemu $(PLAYEMU_QEMU) \
		--images build/exception-probes --extra 1346719300
.PHONY: exception-probes-emulator-test

# DIN MIDI on LPUART4 through the public queue/parser API.
IMX_MIDI_SRC := libplay/boards/imx/startup.S \
                libplay/boards/imx/midi_probe.c \
                libplay/boards/imx/hal_midi_uart_imx.c \
                libplay/boards/imx/hal_exception_imx.c \
                libplay/boards/imx/hal_irq_priority_imx.c \
                libplay/boards/imx/hal_time_imx.c \
                libplay/src/midi.c libplay/src/hal_board.c
build/midi-probes/probe-rt.elf: $(IMX_MIDI_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_MIDI_SRC) -lc -lgcc -o $@
build/midi-probes/probe-plus.elf: $(IMX_MIDI_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_MIDI_SRC) -lc -lgcc -o $@
build/midi-probes/probe-%.bin: build/midi-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
midi-probes: build/midi-probes/probe-rt.bin build/midi-probes/probe-plus.bin
.PHONY: midi-probes
midi-probes-emulator-test: midi-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_midi_probes.py --qemu $(PLAYEMU_QEMU)
.PHONY: midi-probes-emulator-test

# SGTL5000 register setup through the public SDK I2C API.
IMX_CODEC_SRC := libplay/boards/imx/startup.S \
                 libplay/boards/imx/codec_probe.c \
                 libplay/boards/imx/hal_i2c_imx.c \
                 libplay/src/hal_sgtl5000.c \
                 libplay/src/hal_board.c
build/codec-probes/probe-rt.elf: $(IMX_CODEC_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_CODEC_SRC) -lgcc -o $@
build/codec-probes/probe-plus.elf: $(IMX_CODEC_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_CODEC_SRC) -lgcc -o $@
build/codec-probes/probe-%.bin: build/codec-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
codec-probes: build/codec-probes/probe-rt.bin build/codec-probes/probe-plus.bin
.PHONY: codec-probes
codec-probes-emulator-test: codec-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_board_probes.py --qemu $(PLAYEMU_QEMU) \
		--images build/codec-probes --extra 1129268293
.PHONY: codec-probes-emulator-test

# Public audio callback from codec setup through SAI DMA.
IMX_AUDIO_SRC := libplay/boards/imx/startup.S \
                 libplay/boards/imx/audio_probe.c \
                 libplay/boards/imx/hal_cache_imx.c \
                 libplay/boards/imx/hal_deadline_imx.c \
                 libplay/boards/imx/hal_audio_imx.c \
                 libplay/boards/imx/hal_sai_imx.c \
                 libplay/boards/imx/hal_i2c_imx.c \
                 libplay/boards/imx/hal_time_imx.c \
                 libplay/boards/imx/hal_cpu_imx.c \
                 libplay/boards/imx/hal_exception_imx.c \
                 libplay/src/hal_sgtl5000.c \
                 libplay/src/audio_out_core.c \
                 libplay/src/hal_board.c
build/audio-probes/probe-rt.elf: $(IMX_AUDIO_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_AUDIO_SRC) -lm -lc -lgcc -o $@
build/audio-probes/probe-plus.elf: $(IMX_AUDIO_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_AUDIO_SRC) -lm -lc -lgcc -o $@
build/audio-probes/probe-%.bin: build/audio-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
audio-probes: build/audio-probes/probe-rt.bin build/audio-probes/probe-plus.bin
.PHONY: audio-probes
audio-probes-emulator-test: audio-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_board_probes.py --qemu $(PLAYEMU_QEMU) \
		--images build/audio-probes --extra 1096107041
.PHONY: audio-probes-emulator-test

# SAI DMA ring and IRQ handling without the high-level audio adapter.
IMX_SAI_SRC := libplay/boards/imx/startup.S \
               libplay/boards/imx/sai_probe.c \
               libplay/boards/imx/hal_cache_imx.c \
               libplay/boards/imx/hal_sai_imx.c \
               libplay/boards/imx/hal_exception_imx.c \
               libplay/src/hal_board.c
build/sai-probes/probe-rt.elf: $(IMX_SAI_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_SAI_SRC) -lgcc -o $@
build/sai-probes/probe-plus.elf: $(IMX_SAI_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_SAI_SRC) -lgcc -o $@
build/sai-probes/probe-%.bin: build/sai-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -O binary --gap-fill 0xFF $< $@
sai-probes: build/sai-probes/probe-rt.bin build/sai-probes/probe-plus.bin
.PHONY: sai-probes
sai-probes-emulator-test: sai-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_board_probes.py --qemu $(PLAYEMU_QEMU) \
		--images build/sai-probes --extra 1396787489
.PHONY: sai-probes-emulator-test

# USDHC1 single-block read/write and card sync through the public SD API.
IMX_SD_SRC := libplay/boards/imx/startup.S \
              libplay/boards/imx/sd_probe.c \
              libplay/boards/imx/hal_clock_imx.c \
              libplay/boards/imx/hal_time_imx.c \
              libplay/boards/imx/hal_sd_imx.c libplay/src/hal_board.c
build/sd-probes/probe-rt.elf: $(IMX_SD_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_RT_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_RT_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_SD_SRC) -lgcc -o $@
build/sd-probes/probe-plus.elf: $(IMX_SD_SRC) libplay/boards/imx/probe.ld
	@mkdir -p $(dir $@)
	$(IMX_CC) $(IMX_FLAGS) $(LP_IMX_PLUS_CFLAGS) -nostdlib \
		-Wl,--gc-sections,--defsym=APP_ORIGIN=$(LP_IMX_PLUS_APP_ORIGIN) \
		-T libplay/boards/imx/probe.ld $(IMX_SD_SRC) -lgcc -o $@
# The probe copies initialized ACMD23/AC12 defaults from flash at reset.
build/sd-probes/probe-%.bin: build/sd-probes/probe-%.elf
	$(IMX_OBJCOPY) -j .isr_vector -j .text -j .data -O binary --gap-fill 0xFF $< $@
sd-probes: build/sd-probes/probe-rt.bin build/sd-probes/probe-plus.bin
.PHONY: sd-probes
sd-probes-emulator-test: sd-probes
	@test -x $(PLAYEMU_QEMU) || { echo "Set PLAYEMU_QEMU to a built PlayEmu QEMU" >&2; exit 2; }
	$(PYTHON) tools/check_sd_probes.py --qemu $(PLAYEMU_QEMU)
.PHONY: sd-probes-emulator-test
