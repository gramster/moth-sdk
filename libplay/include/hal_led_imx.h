/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* Zero means the i.MX LED sender initialized and has not seen a DMA error.
 * Nonzero values are diagnostic; hal_ws2812_frame drops frames on failure. */
uint32_t hal_led_imx_status(void);
