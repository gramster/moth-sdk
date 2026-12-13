/* SPDX-License-Identifier: MIT */
#ifndef LIBPLAY_HAL_CACHE_IMX_H
#define LIBPLAY_HAL_CACHE_IMX_H

#include <stdint.h>

/* Set only after the 32 KiB OCRAM DMA region is configured as non-cacheable. */
extern volatile uint8_t hal_cache_imx_dma_window_active;
int hal_cache_imx_enable(void);
int hal_cache_imx_enable_icache_only(void);

#endif
