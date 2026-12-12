/* SPDX-License-Identifier: MIT */
/* Early memory hook required by startup_app.S. */
#include "hal_semc_imx.h"
#if defined(LIBPLAY_BOOT_PAD_MARKER)
#include "hal_led_imx.h"
#include "play_hal.h"
#endif
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this hook"
#endif

#if defined(LIBPLAY_BOOT_PAD_MARKER)
/* Diagnostic only. The LED sender uses initialized DTCM and fixed OCRAM;
 * external SDRAM is not available at this point. */
void hal_boot_pad_marker_imx(uint32_t code)
{
#if defined(LIBPLAY_BOOT_PAD_MARKER_RANGE_FIRST)
    if (code < LIBPLAY_BOOT_PAD_MARKER_RANGE_FIRST ||
        code > LIBPLAY_BOOT_PAD_MARKER_RANGE_LAST) return;
#elif defined(LIBPLAY_BOOT_PAD_MARKER_ONLY)
    if (code != LIBPLAY_BOOT_PAD_MARKER_ONLY
#if defined(LIBPLAY_BOOT_PAD_MARKER_ALSO)
        && code != LIBPLAY_BOOT_PAD_MARKER_ALSO
#endif
        ) return;
#endif
    /* The first entry is top-left on the physical Play+. A green entry
     * begins a stage count; an error uses a colored first entry and up
     * to 15 further green entries for the low nibble of the error code.
     * This marker cannot run if PLL2 PFD2 itself is unavailable. */
    uint8_t rgb[16u * 3u] = {0};
    if (code < 0x100u) {
        uint32_t count = code > 16u ? 16u : code;
        for (uint32_t i = 0u; i < count; ++i) rgb[i * 3u + 1u] = 32u;
    } else {
        if ((code & 0xf00u) == 0x100u) rgb[0] = 32u; /* clock: red */
        else if ((code & 0xf00u) == 0x200u) rgb[2] = 32u; /* cache: blue */
        else { rgb[0] = 32u; rgb[2] = 32u; } /* SEMC: magenta */
        uint32_t count = code & 15u;
        for (uint32_t i = 1u; i <= count; ++i) rgb[i * 3u + 1u] = 32u;
    }
    hal_ws2812_init();
    if (hal_led_imx_status() != 0u) return;
    hal_ws2812_frame(rgb, 16);
    for (uint32_t i = 0u; i < 20000000u && hal_ws2812_busy(); ++i) { }
#if !defined(LIBPLAY_BOOT_PAD_MARKER_ONLY)
    hal_led_imx_diag_rearm();
#endif
}

void hal_boot_pad_bits_imx(uint16_t bits)
{
    uint8_t rgb[16u * 3u] = {0};
    for (uint32_t i = 0u; i < 16u; ++i)
        if (bits & (1u << i)) rgb[i * 3u + 1u] = 32u;
    hal_ws2812_init();
    if (hal_led_imx_status() != 0u) return;
    hal_ws2812_frame(rgb, 16);
    for (uint32_t i = 0u; i < 20000000u && hal_ws2812_busy(); ++i) { }
}

void hal_boot_pad_rgb_bits_imx(uint16_t red, uint16_t green, uint16_t blue)
{
    uint8_t rgb[16u * 3u] = {0};
    for (uint32_t i = 0u; i < 16u; ++i) {
        uint16_t bit = (uint16_t)(1u << i);
        rgb[i * 3u] = (red & bit) ? 32u : 0u;
        rgb[i * 3u + 1u] = (green & bit) ? 32u : 0u;
        rgb[i * 3u + 2u] = (blue & bit) ? 32u : 0u;
    }
    hal_ws2812_init();
    if (hal_led_imx_status() != 0u) return;
    hal_ws2812_frame(rgb, 16);
    for (uint32_t i = 0u; i < 20000000u && hal_ws2812_busy(); ++i) { }
}
#endif

int board_memory_init(void)
{
    uint32_t result = hal_semc_imx_init();
#if defined(LIBPLAY_BOOT_PAD_MARKER)
    hal_boot_pad_marker_imx(result == 0u ? 1u : result);
#endif
    return (int)result;
}
