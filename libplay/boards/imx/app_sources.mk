# Portable libplay services and RT1062 board backends suitable for application
# links. Applications supply their own source files, linker layout and policy.
# Board image origins and limits live here so applications select a board
# without duplicating its hardware contract in their own build rules.
LP_IMX_CPUFLAGS := -mcpu=cortex-m7 -mthumb -mfpu=fpv5-sp-d16 -mfloat-abi=hard
LP_IMX_RT_CFLAGS := -DLIBPLAY_BOARD_RT
LP_IMX_PLUS_CFLAGS := -DLIBPLAY_BOARD_PLUS
# Applications opt in to the portable exFAT backend. This avoids symbol
# collisions with applications that supply their own FatFs instance.
LP_IMX_FATFS ?= 0
ifeq ($(LP_IMX_FATFS),1)
CFLAGS += -DLIBPLAY_FATFS=1
endif
LP_IMX_RT_APP_ORIGIN := 0x60020000
LP_IMX_RT_FLASH_LENGTH := 0x1e0000
# Reserve 1 KiB for an independently linked RT entry block.
LP_IMX_RT_BUNDLE_APP_ORIGIN := 0x60020400
LP_IMX_RT_BUNDLE_FLASH_LENGTH := 0x1dfc00
# Compatibility aliases for older applications.
LP_IMX_RT_STOCK_BOOT_APP_ORIGIN := $(LP_IMX_RT_BUNDLE_APP_ORIGIN)
LP_IMX_RT_STOCK_BOOT_FLASH_LENGTH := $(LP_IMX_RT_BUNDLE_FLASH_LENGTH)
LP_IMX_PLUS_APP_ORIGIN := 0x60030000
LP_IMX_PLUS_FLASH_LENGTH := 0x1d0000

LP_IMX_COMMON_SRC := \
    libplay/src/audio_out_core.c \
    libplay/src/hal_fw_update.c \
    libplay/src/encoder_core.c \
    libplay/src/fat32.c \
    libplay/src/hal_board.c \
    libplay/src/hal_debug_state.c \
    libplay/src/hal_display_font.c \
    libplay/src/hal_eve_cmd.c \
    libplay/src/hal_input.c \
    libplay/src/hal_keypad_map.c \
    libplay/src/hal_knobs15.c \
    libplay/src/hal_knobs_map.c \
    libplay/src/hal_leds.c \
    libplay/src/hal_midi_sync.c \
    libplay/src/hal_sgtl5000.c \
    libplay/src/hal_touch.c \
    libplay/src/hal_ui.c \
    libplay/src/hal_ui_font.c \
    libplay/src/midi.c \
    libplay/src/midi_sync_core.c \
    libplay/src/sample_wav.c \
    libplay/src/sd_io.c

LP_IMX_BOARD_SRC := \
    libplay/boards/imx/board_memory_imx.c \
    libplay/boards/imx/hal_cache_imx.c \
    libplay/boards/imx/hal_clock_imx.c \
    libplay/boards/imx/hal_audio_imx.c \
    libplay/boards/imx/hal_buttons_mux_imx.c \
    libplay/boards/imx/hal_cpu_imx.c \
    libplay/boards/imx/hal_deadline_imx.c \
    libplay/boards/imx/hal_display_imx.c \
    libplay/boards/imx/hal_encoder_imx.c \
    libplay/boards/imx/hal_eve_bus_imx.c \
    libplay/boards/imx/hal_exception_imx.c \
    libplay/boards/imx/hal_i2c_imx.c \
    libplay/boards/imx/hal_init_imx.c \
    libplay/boards/imx/hal_irq_cost_imx.c \
    libplay/boards/imx/hal_irq_priority_imx.c \
    libplay/boards/imx/hal_keypad_imx.c \
    libplay/boards/imx/hal_keypad_irq_imx.c \
    libplay/boards/imx/hal_keypad_reset_imx.c \
    libplay/boards/imx/hal_led_frame_imx.c \
    libplay/boards/imx/hal_midi_uart_imx.c \
    libplay/boards/imx/hal_power_imx.c \
    libplay/boards/imx/hal_sai_imx.c \
    libplay/boards/imx/hal_sd_imx.c \
    libplay/boards/imx/hal_semc_imx.c \
    libplay/boards/imx/hal_systick_imx.c \
    libplay/boards/imx/hal_time_imx.c \
    libplay/boards/imx/hal_usb_imx.c \
    libplay/boards/imx/hal_ws2812_imx.c

LP_IMX_FATFS_SRC := libplay/src/fatfs_bridge.c \
    libplay/vendor/fatfs/ff.c libplay/vendor/fatfs/ffunicode.c
LP_IMX_SRC := $(LP_IMX_COMMON_SRC) $(LP_IMX_BOARD_SRC) \
    $(if $(filter 1,$(LP_IMX_FATFS)),$(LP_IMX_FATFS_SRC))
# Applications choose whether midi_port.c is built with HAL_USB_MIDI=1.
LP_IMX_MIDI_PORT_SRC := libplay/src/midi_port.c
