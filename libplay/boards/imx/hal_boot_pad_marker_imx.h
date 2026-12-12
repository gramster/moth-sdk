/* SPDX-License-Identifier: MIT */
#ifndef HAL_BOOT_PAD_MARKER_IMX_H
#define HAL_BOOT_PAD_MARKER_IMX_H

#include <stdint.h>

/* Opt-in startup diagnostic. Values 1..16 light that many green pads;
 * values >= 0x100 encode a colored failure class and low nibble. */
#if defined(LIBPLAY_BOOT_PAD_MARKER)
void hal_boot_pad_marker_imx(uint32_t code);
/* Diagnostic only: show a 16-bit value, least significant bit at top left. */
void hal_boot_pad_bits_imx(uint16_t bits);
void hal_boot_pad_rgb_bits_imx(uint16_t red, uint16_t green, uint16_t blue);
#else
static inline void hal_boot_pad_marker_imx(uint32_t code) { (void)code; }
#endif

#endif
