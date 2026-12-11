# Play-family SDK API portability

`play_hal.h` is the historical K66 API. Moth links on all three boards because
it uses a supported subset; the header alone does not promise that every
declared symbol exists on Play RT or Play+. This inventory compares the K66
and RT SDK objects used by Moth before dead-code removal. The RT and Play+
source manifests are the same, selected by board define.

## Available on all three boards

The current application-facing path includes `hal_board_info()`, initialization,
panel events, keypad, encoder and knobs, LED frames, EVE command/display and
RAM_G readback, SD block I/O and FAT32, float stereo audio output, DIN MIDI,
and the parsed USB MIDI port. EVE snapshot control/read calls now link on all
three boards. PlayEmu checks command submission, completion and read bounds,
but does not rasterize `CMD_SNAPSHOT` into RAM_G; captured pixels require
hardware verification. Other M7 implementations are tested in PlayEmu QEMU;
K66 is the only hardware-tested SDK backend. See the probe targets in the
root Makefile and Moth's `docs/PLAY_FAMILY_PORT.md` for test scope.

## Declared in `play_hal.h`, absent from the M7 source manifest

| Area | Calls | Status |
| --- | --- | --- |
| SD write scheduling | `hal_sd_write_multi_{start,step,abort}`, `hal_sd_write_block_{start,step,abort}` | K66 only. M7 provides synchronous `hal_sd_write_block()` and `hal_sd_sync()`; the FAT32 save path works in QEMU. Do not assume bounded write latency on M7. |
| IRQ diagnostics | `hal_irq_cost_{add,get,reset}`, `hal_systick_cost()`, `_reset()` | K66 only. M7 audio exposes callback and ISR cycle counters separately. |
| K66 startup/fault diagnostics | `hal_boot_{stage,heartbeat,fault}`, `hal_panic()`, `hal_clock_{init,app_init}()`, `hal_sdram_init()` | K66 only. M7 startup owns its clock and SEMC sequence; applications call `hal_init()`. |
| K66 USB helpers | `hal_usb_midi_send()`, `hal_usb_set_midi_sink()` | Use `midi_port.h` for the portable parsed USB MIDI path. M7 USB controller APIs differ internally. |
| Legacy video helpers | `hal_video_{display_rects,display_test,present_rgb565,frames}`, `hal_video_test_colour()` | K66 only. Use EVE command/display APIs for portable UI. |
| K66 pin guard | `pin_claim()` | K66 only. M7 pin ownership is handled inside its board drivers. |

Other public headers contain board-specific facilities (`hal_flash_k66.h`,
`hal_semc_imx.h`, etc.). Applications should build the source manifest for
their target and link a minimal use of each needed API before depending on it.
The next cross-board SDK work is to move the portable API into a header whose
declarations are actually linked on all boards, retain K66 compatibility in
`play_hal.h`, and fill missing services where applications need them. This
inventory is a link-surface audit, not a physical hardware test.
