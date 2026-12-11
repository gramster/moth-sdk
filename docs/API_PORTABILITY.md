# Play-family SDK API portability

`play_hal.h` includes the historical K66 API. Moth links on all three boards
because it uses a supported subset. K66-only declarations are now hidden when
`LIBPLAY_BOARD_RT` or `LIBPLAY_BOARD_PLUS` is selected, and
`HAL_HAS_K66_LEGACY_API` is zero for those targets. This inventory compares
the K66 and RT SDK objects used by Moth before dead-code removal. The RT and
Play+ source manifests are the same, selected by board define.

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
The IRQ cost API also links on every board. M7 records SysTick automatically;
other IRQ IDs require their handler to call `hal_irq_cost_add()`.

## K66-only calls hidden from M7 builds

| Area | Calls | Status |
| --- | --- | --- |
| SD multi-block write scheduling | `hal_sd_write_multi_{start,step,abort}` | K66 only. M7 now has a resumable single-block CMD24 path in addition to synchronous writes; CMD25 sessions and ACMD23 pre-erase are not yet implemented. |
| K66 startup/fault diagnostics | `hal_boot_{stage,heartbeat,fault}`, `hal_panic()`, `hal_clock_{init,app_init}()`, `hal_sdram_init()` | K66 only. M7 startup owns its clock and SEMC sequence; applications call `hal_init()`. |
| K66 USB helpers | `hal_usb_midi_send()`, `hal_usb_set_midi_sink()` | Use `midi_port.h` for the portable parsed USB MIDI path. M7 USB controller APIs differ internally. |
| Legacy video helpers | `hal_video_{display_rects,display_test,present_rgb565,frames}`, `hal_video_test_colour()` | K66 only. Use EVE command/display APIs for portable UI. |
| K66 pin guard | `pin_claim()` | K66 only. M7 pin ownership is handled inside its board drivers. |

Other public headers contain board-specific facilities (`hal_flash_k66.h`,
`hal_lmem.h`, `hal_semc_imx.h`, etc.). The K66 flash and LMEM headers reject
M7 builds; K66 retained diagnostics and USB vendor injection calls are hidden
from M7 builds. `hal_ui_fonts_init()` is supplied by the optional
`libplay/src/ui_fonts.c` plus its generated font assets, not by the base M7
source manifest. Applications should build the source manifest for
their target and link a minimal use of each needed API before depending on it.
The remaining cross-board SDK work is to fill missing services where
applications need them. This inventory is a link-surface audit, not a physical
hardware test.
