# moth-sdk

An open-source bare-metal C SDK and host simulator for the Polyend Play family. The K66 Play backend is hardware-tested; Play RT and Play+ Cortex-M7 backends are in development.

> **Disclaimer:** This is an unofficial community SDK. It is not affiliated with, endorsed by, or supported by Polyend. Flashing your own firmware is at your own risk.

## Play-family port status

For application development, start with the [platform API guide](docs/API_REFERENCE.md)
and the [standalone app example](apps/README.md).

For the current cross-board API surface and K66-only calls still declared in
the historical `play_hal.h`, see [API portability](docs/API_PORTABILITY.md).

Moth's Lean build has been tested on physical Play RT and Play+ units.
Lean used a hybrid RT entry. Current Moth builds its own RT entry block
and K66 companion from source. See the
[Moth release guide](https://github.com/gramster/moth/blob/main/docs/IMX_RELEASE.md)
for validation status and current packaging commands. The boards
have distinct application origins and external RAM banks, exposed through
`hal_board_info()` in `libplay/include/hal_board.h`. Each requires its own image.
The i.MX backend uses keypad interrupt wakeups with foreground FIFO draining,
bounded I²C transactions and a recovery poll. Set `LP_IMX_FATFS=1` before
including the i.MX manifest to enable the FatFs bridge for FAT32 and exFAT.
The K66 build keeps its existing FAT32 implementation.
For M7 application builds, `libplay/boards/imx/app_sources.mk` also exports
the Cortex-M7 flags, board defines, application origins and flash windows.
Applications can include that manifest instead of repeating those values.
The offline M7 packager reads its origin and window from the same manifest;
`make board-test m7-image-test` checks the C board API and package contract
against it.

Applications can use `hal_fw_update.h` for board-selected firmware staging and
installation. The application supplies SD file discovery, a staging buffer and
progress UI; the SDK validates the image and performs the board flash operation.
`hal_fw_update_available()` currently reports support only on K66 Play. RT and
Play+ reject installation until their bootloader and recovery contracts are
validated. The API keeps K66 image details out of application code.

`make board-probes CROSS=/path/to/arm-none-eabi-` builds minimal Cortex-M7
reset probes for both RT boards. With PlayEmu built in `../playemu`, run
`make board-probes-emulator-test CROSS=/path/to/arm-none-eabi-` to verify that
each image executes at its own application origin and writes the correct board
marker to DTCM. These probes do not initialize Play peripherals or run Moth.
Moth's integration and verification plan is in its `docs/PLAY_FAMILY_PORT.md`.

The i.MX port now has emulator-tested GPT1 timing, keypad/encoder input, and
an early two-bank SEMC initializer under `libplay/boards/imx/`. Run
`make clock-probes-emulator-test` to check the PLL2/PFD2/SEMC clock contract.
Run `make systick-probes-emulator-test` to verify the M7 vector table and
repeated input tick interrupts using the measured core rate. The same probe
checks the public IRQ cost and SysTick cost APIs, including counter reset.
The M7 backend records SysTick automatically; applications and other drivers
can add measurements for the remaining IRQ IDs with `hal_irq_cost_add()`.
Moth's `apps/port_probe` runs the actual SEMC initializer and checks both RAM
banks with `make memory-check`; this uses a probe-only safe FlexSPI clock state
because PlayEmu starts without Polyend's loader. These checks do not establish
the clock state or SDRAM timing on physical RT and Play+ boards. The full Moth
application now links and boots in PlayEmu on both M7 targets with a serialized
project and audible PCM. Play+ and the RT stock-boot diagnostic have also
booted on physical hardware.

The RT1062's configurable FlexRAM is 512 KiB total. The SDK M7 reset entry
selects 128 KiB ITCM, 256 KiB DTCM and 128 KiB OCRAM before copying data or
using the stack. It also disables inherited RT watchdogs and stops SysTick
before initializing application data. The linker definitions enforce the
corresponding TCM bounds;
the separate fixed 512 KiB OCRAM remains available at `0x20200000`. Moth's
QEMU integration checks the FlexRAM register writes and linker stack top.
The vector table reserves IRQs 0..175, covering the RT1062's named sources
through IRQ 173. The RT reset code begins at image offset `0x32c`.

`tools/make_m7_image.py` emits a single-stream Intel HEX candidate. For
example, run `python3 tools/make_m7_image.py --board plus --elf app.elf --input app.bin --output app-offline.ppf`. It
checks the ELF vector origin against the selected board, confirms the binary
contains those vectors, and checks the reset, stack and flash bounds. The
plain image is for offline inspection. For original Play RT, pass
`--stock-play-ppf /path/to/your/PolyendPlay_v1.6.0.ppf` to preserve the
user-supplied stock K66 stream byte for byte. The generated RT stream keeps
the stock record positions, lengths and address records, replacing their data
and start address while padding the unused RT window with `0xff`.
The plain RT image has returned to recovery on physical hardware. For the
physically booted layout, link the application at `0x60020400` and pass
`--rt-stock-boot` as well. This preserves the supplied stock application's
first 1 KiB and branches from its reset entry to Moth. The stock PPF must
contain the Play RT v1.6.0 boot block. This legacy SDK option was used
for bring-up. Moth's release workflow uses neither stock input option.
The packager checks both source streams and rejects unsafe K66 flash
configuration. The SDK does not bundle Polyend firmware; the output uses the
user-supplied stock file.

For Play+, pass `--stock-plus-ppf /path/to/your/PlayPlus_v1.3.0.ppf` to retain
that file's single-stream HEX record layout. The packager validates its
origin, continuity, vector/start agreement and checksums before replacing
the application bytes and padding the remainder with erased flash. It does
not add a signature or establish bootloader acceptance.

The logical LED frame now follows the selected board: the hardware-tested
K66 Moth driver addresses two 24-bit wire slots per keypad position (322
total), while both M7 stock images use one 48-byte entry per position (161
total).
`make led-test led-test-rt led-test-plus` checks all three mappings. Stock
firmware traces establish the M7 frame length and encoding, but
`hal_led_frame_imx_encode()` reproduces the stock 161-entry wire format;
its host test can also compare against a local raw PlayEmu capture. The
shared RT/Play+ LPSPI4 and eDMA sender now drives this frame from an OCRAM
buffer. Run `make led-probes-emulator-test` to check initialization, two
successive DMA transfers, and the captured frame on both emulator models.
This is an emulator result, not a hardware waveform/color
test. Physical channel order and pad wiring remain unverified.

The RT/Play+ FT81x bus now has an LPSPI3 backend under
`libplay/boards/imx/`. `make eve-probes-emulator-test` confirms both boards
initialize the panel through `hal_display_init`, read EVE ID `0x7c` and PCLK
through `hal_eve_read_reg`, verify RAM_G readback and CRC, and submit a
display-list swap after the LED bus has configured their shared clock root.
The probe also sends text through the FT81x CMDB path and verifies a UI
rectangle display list. The shared command writer uses the measured M7 core
cycle rate for its timeouts. Moth's full app reaches display swaps in QEMU;
physical panel timing still needs validation.
The command-list, RAM_G font-upload and video writers now use a shared
board-selected EVE byte transport, and compile for K66, RT and Play+.

`make midi-probes-emulator-test` checks the RT/Play+ LPUART4 DIN MIDI
backend through the public `hal_midi_uart_*` API. Both emulated boards
transmit a note, receive three bytes through IRQ 23, and parse a CC. The
physical DIN jacks and transmit polarity have not been measured.

Play+ also exposes its separate active-high GPIO1_IO20 input as
`HAL_EV_BUTTON` ID 20, outside the twelve-channel button mux. The SDK polls
it every 50 ms, reports press and release edges, and identifies it as
`direct12` through `hal_buttons_mux_name(12)`. This is the power button.
Applications decide how long to hold it before calling `hal_power_off()`.

The physical Play+ input survey now configures both TCA8418 keypads: each
returns CFG `0xB9`, with no I2C errors and pad events arriving. The original
LPI2C1 stall came from using the stock board setup's preliminary SCL mux
value (`0x02`); the later stock RT/Play+ bus wrapper sets `0x12` to enable
the input path and overrides the timing register. The SDK follows those
final values and performs the stock keypad reset before configuration.
The M7 keypad driver can still poll one configured chip at 20 ms intervals
if its peer fails; `hal_keypad_status_t.ready` means both configured. On M7,
`last_error` records TX FIFO count in bits 31–28, logical bus in bits 27–24,
LPI2C MSR in bits 23–8, and transfer step in bits 7–0.

The survey also verified Play+ button IDs and encoders 0–14 in physical
order. The initial aliasing by eight came from the encoder initializer
clearing GPIO2_IO17's output direction, mistaking it for XBAR input 17.
Apps can read per-bit mux output mismatch counts with
`hal_buttons_mux_select_mismatches(bit)`.

`make sd-probes-emulator-test` checks RT/Play+ USDHC1 card initialization,
single-block read/write/readback, a resumable CMD24 write that yields across
calls, resumable three- and two-block CMD25 sessions with and without ACMD23/automatic
CMD12, abort and reinitialization, fast clock selection, and CMD13 sync on
disposable emulator cards. M7 bulk reads now use CMD18 with automatic CMD12;
the probe checks a three-sector readback. Physical card timing remains
unverified.

Applications can use `hal_sgtl5000.h` to configure the Play-family codec
without depending on Moth. The caller supplies the I2C bus, codec address,
delay callback and optional board control pin callback; the driver verifies
the chip ID and leaves both analog outputs muted until explicitly enabled.
`make sgtl5000-test codec-probes-emulator-test` checks its safety behavior on
the host and register setup on both M7 emulator boards. The SDK also provides
an application-neutral SAI1 stereo DMA ring and a `play_hal.h` audio callback
adapter for RT and Play+. `make sai-probes-emulator-test` checks half/major
interrupts; `make audio-probes-emulator-test` checks the codec, output mute,
gain ramp and application callback together in PlayEmu QEMU. These probes do
not measure physical SAI clocks, output wiring or audible fidelity.

`hal_cpu_cycles_per_us()` provides a common core timing contract after HAL
initialization: K66 uses its established 180 MHz setting, while RT and Play+
return the startup measurement. Applications need no board selection for
cycle-based budgets.
`hal_deadline_start()`, `hal_deadline_expired()`,
`hal_deadline_elapsed_us()` and `hal_timer_cycles()` also work across all three
boards; the M7 time probe checks expiration across a DWT counter wrap.

`make exception-probes-emulator-test` verifies the M7 writable vector table,
PendSV request, and board-mapped interrupt priority API on both boards.
These replace the composer's direct NVIC writes; the full app now links on M7.

## Layout

- `libplay/`: the hardware abstraction library: `include/` (start with `play_hal.h`), `src/` (drivers, startup code), linker scripts and `app.mk` (build rules for apps).
- `apps/`: example applications: `hello_play` (the template for a new app), `selftest` (hardware self-test), `audio_sine` (audio output).
- `sim/`: `play-sim`, a host simulator that runs the unchanged app and libplay code on a PC, with an EVE display model, panel, MIDI and ALSA audio.
- `tests/`: host unit tests (MIDI, audio, FAT32, encoders, knobs, touch, LEDs, UI, flashing tool).
- `tools/`: flashing, screenshot, font-packing and image-packaging utilities.
- `assets/fonts/`: the UI fonts (SIL OFL) and their converted EVE blocks.

## Requirements

- **Firmware:** the [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) for `arm-none-eabi` (tested with 14.2) on `PATH`, or pass its prefix: `make CROSS=/path/to/bin/arm-none-eabi- ...`.
- **Host tests:** `gcc`, GNU `make` and Python 3.8+. The core FAT32 tests make
  their own images; the card-layout tests additionally need `mkfs.fat`
  (dosfstools), `mkfs.exfat` (exfatprogs) and `sgdisk` (gdisk).
- **Simulator:** x86-64 Linux with the X11 and ALSA development headers (Debian/Ubuntu: `libx11-dev libasound2-dev`).
- **Python packages:** `pip install -r requirements.txt` (pyusb for talking to the device, Pillow for the font tools and simulator tests).

## Quick start

```bash
make test               # all host unit tests (no hardware needed)
make sim                # run hello_play in the host simulator
make sim-test           # scripted simulator screenshot tests
make selftest-image     # build build/selftest_p0_0xb1000.ppf
make flash IMG=selftest # flash it (the Play must be in its USB update mode)
```

`make flash-permissions` installs a udev rule so the flashing tools can open the device without root.

### Flashing safety

`tools/play_flash.py` only ever erases and writes the application window (`0x0..0xB0FFF`); it refuses raw binaries, images with records outside that window, images that fail the bootloader contract (stack pointer, reset vector, flash configuration field) and images that were not packaged by `tools/make_app_image.py`. After flashing it reads the image back over USB and compares it. Use `make flash-dry IMG=...` to check an image without touching the device.

## Writing an app

Start from `apps/hello_play/main.c` and see [apps/README.md](apps/README.md) for building an app in its own repository against this SDK. Diagnostics that every libplay image exposes over USB are documented in `libplay/include/hal_debug.h`.

## Third-party code and provenance

- `libplay/src/hal_usb.c`: the USB control-endpoint engine is a port of the Teensy 3.x core library's `usb_dev.c` (PJRC.COM, LLC).
- `libplay/src/hal_audio.c`: the SGTL5000 power-up sequence and the I2S settings follow the Teensy Audio Library (Paul Stoffregen).
- `libplay/include/mk66_regs.h`: generated from NXP's MK66F18 CMSIS-SVD file.
- Fonts in `assets/fonts/`: SIL Open Font License 1.1.

Their licence texts are in the files concerned and in [THIRD_PARTY.md](THIRD_PARTY.md).

## Interoperability & USB IDs

- **Bootloader update protocol:** `tools/play_flash.py` implements a clean-room host client for the device's USB HID update mode (`16D0:0EA0`), developed through black-box USB protocol observation on user-owned hardware solely for interoperability. No vendor bootloader code or firmware is included.
- **USB Vendor/Product IDs:** Applications built with `libplay` use `pid.codes` test IDs (`1209:0001` for vendor-debug, `1209:0002` for composite USB-MIDI) pending a dedicated `1209:xxxx` allocation from `pid.codes`.

## License

The SDK is licensed under the [MIT License](LICENSE). Third-party components keep their own licences; see [THIRD_PARTY.md](THIRD_PARTY.md).
