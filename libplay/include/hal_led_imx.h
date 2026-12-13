/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* Zero means the i.MX LED sender initialized and has not seen a DMA error.
 * Nonzero values are diagnostic; hal_ws2812_frame drops frames on failure. */
uint32_t hal_led_imx_status(void);
typedef struct {
    uint32_t status;
    uint32_t active;
    uint32_t frames_started;
    uint32_t frames_completed;
    uint32_t busy_polls;
} hal_led_imx_snapshot_t;
void hal_led_imx_snapshot(hal_led_imx_snapshot_t *out);
#if defined(LIBPLAY_BOOT_PAD_MARKER)
/* Startup diagnostic only: stop/reinitialize the sender after a marker frame
 * so a stale DMA/SPI busy indication cannot hide the next stage. */
void hal_led_imx_diag_rearm(void);
#endif
