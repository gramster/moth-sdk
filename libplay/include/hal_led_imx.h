/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* Zero means the i.MX LED sender initialized and has not seen a DMA error.
 * Nonzero values are diagnostic; hal_ws2812_frame drops frames on failure. */
uint32_t hal_led_imx_status(void);
#if defined(LIBPLAY_BOOT_PAD_MARKER)
/* Startup diagnostic only: stop/reinitialize the sender after a marker frame
 * so a stale DMA/SPI busy indication cannot hide the next stage. */
void hal_led_imx_diag_rearm(void);
#endif
