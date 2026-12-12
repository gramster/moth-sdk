/* SPDX-License-Identifier: MIT */
#ifndef HAL_BOOT_PAD_MARKER_IMX_H
#define HAL_BOOT_PAD_MARKER_IMX_H

#include <stdint.h>

/* Opt-in startup diagnostic. Values 1..16 light that many green pads;
 * values >= 0x100 encode a colored failure class and low nibble. */
#if defined(LIBPLAY_BOOT_PAD_MARKER)
void hal_boot_pad_marker_imx(uint32_t code);
#else
static inline void hal_boot_pad_marker_imx(uint32_t code) { (void)code; }
#endif

#endif
