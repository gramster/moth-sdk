# libplay platform API

This guide is for applications using moth-sdk as a Play-family platform SDK.
The C headers in `libplay/include/` define the exact types, return values and
limits. The K66 backend has been tested on hardware; RT Play and Play+ have
been exercised in PlayEmu QEMU and still need physical validation. See
[API portability](API_PORTABILITY.md) for the calls that remain K66-only.

## Select and build a board

Include `play_hal.h` and the peripheral headers an application uses. Select
exactly one of `LIBPLAY_BOARD_K66`, `LIBPLAY_BOARD_RT` or
`LIBPLAY_BOARD_PLUS` at build time. A legacy build with no selection defaults
to K66. `hal_board_info()` returns the selected identity, application origin
and external RAM layout; it does not probe the connected hardware.

For K66 applications, include `libplay/app.mk` in your Makefile. It exports
the compiler flags, object sets, linker scripts and `LP_IMAGE` packager; see
[the standalone app example](../apps/README.md). RT and Play+ applications
can use `libplay/boards/imx/app_sources.mk` for `LP_IMX_CPUFLAGS`, the two
board defines, application origins, flash lengths and `LP_IMX_SRC`. The
application supplies its own sources, link layout and policy. An RT image is
not interchangeable with a Play+ or K66 image.

The board startup calls `hal_init()` before `main()`. Initialize only the
services your application uses and keep its event loop and UI in the app.
The SDK does not choose tracks, instruments, file names, or screen pages.

## Controls and lights

`hal_input_poll(&event)` removes one queued panel event, returning `false`
when empty. `HAL_EV_PAD` uses `id = row * 20 + col` for the 8 by 20 pad grid;
`HAL_EV_BUTTON` uses `id = 8 + mux_channel`. Both use `value = 1` for press
and `0` for release. Play+ also reports its separate direct input as button
ID `HAL_BUTTON_POWER_ID` (20), also named `HAL_BUTTON_DIRECT12_ID` for
compatibility. The SDK reports press/release edges; the application decides
how long a press must be held before shutdown. `hal_power_button_id()` returns
that ID on Play+ and `-1` where no power button is mapped. After the button
is released and file writes have been flushed, `hal_power_off()` requests
power removal through the Play+ power latch. It returns `-1` on unsupported
boards and `-2` while the button is still pressed.

Use `hal_encoder_poll()` for main encoder detents (`-1`, `0`, `+1`) and
`hal_knobs15_take_delta(slot)` for the 15 knob positions. `hal_knobs15_get()`
also exposes the latest filtered value and touch state. `hal_leds_set_pad()`,
`hal_leds_set_keypad()` and `hal_leds_show()` build and send a logical RGB LED
frame. The SDK selects each board's wire format. The M7 LED color order and
physical pad wiring still require hardware checks.

## Audio and time

`hal_audio_start(callback)` starts board audio. The callback receives
separate writable `float *left` and `float *right` buffers of `frames`
samples; the current contract is 44,100 Hz and 128 frames per block
(`HAL_SAMPLE_RATE`, `HAL_BLOCK_FRAMES`). Keep the callback bounded and avoid
blocking SD, display and file operations in it. `hal_audio_output_mute()`,
`hal_audio_output_set_db()`, and `hal_audio_output_select()` control output;
`hal_audio_load()` and the callback counters expose load and underruns. The
lower-level codec and SAI interfaces are in `hal_sgtl5000.h` and
`hal_sai_imx.h` for applications that need them.

`hal_millis()` and `hal_micros()` provide elapsed time. `hal_timer_cycles()`
and `hal_cpu_cycles_per_us()` support cycle budgets after HAL clock setup.
For an interrupt-independent timeout, use `hal_deadline_start()` and
`hal_deadline_expired()`; current safe timeout length is at most three
seconds. The K66 PIT callback API is K66-only.

## Display, storage and MIDI

`hal_display_init()` sets up the FT81x. `hal_display_lines()` and
`hal_display_message()` are simple text helpers. `hal_eve_cmd.h` exposes
display-list commands; `hal_display_upload_ramg()` writes and verifies
assets, reserving up to three bytes beyond the requested length for padding.
`hal_display_probe()`, `hal_display_check()` and
`hal_display_recover()` expose panel health. Applications own their draw
schedule, fonts and screen layout.

`hal_sd_init()` and `hal_sd_read_block()`/`hal_sd_write_block()` address
512-byte card sectors. `hal_sd_read_blocks()` performs a bulk read. For
bounded writes, use the resumable `hal_sd_write_block_*` or
`hal_sd_write_multi_*` calls and honor their busy/error returns. `fat32.h`
provides a filesystem above these blocks; `sd_io.h` provides a resumable
atomic file save. The application owns the card layout, projects and samples.

`midi_port.h` provides `midi_poll()`, `midi_send()` and `midi_stats()` for
`MIDI_PORT_DIN` and `MIDI_PORT_USB`. Poll returns a parsed `midi_msg_t` from
`midi.h`; a received SysEx pointer lasts only until the next poll on that
port. USB MIDI requires a build with `HAL_USB_MIDI=1` and its USB MIDI driver.
The direct transport APIs are in `hal_midi_uart.h` and `hal_usb_midi.h`.

## Diagnostics and firmware updates

`hal_irq_cost_get()` and `hal_audio_load()` expose timing costs; `hal_debug.h`
documents the USB diagnostic interface. `hal_fw_update.h` offers a
board-selected staging and validation API. The application provides file
discovery, a buffer and progress UI. Call `hal_fw_update_available()` before
offering installation. It currently permits installation only on K66;
RT and Play+ return unsupported until their bootloader and recovery contracts
have been verified on hardware.
