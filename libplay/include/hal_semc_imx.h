/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* Configure Play RT/Play+ two-bank SDRAM at 0x80000000 and 0x81000000.
 * Call once before any external-RAM access, with D-cache disabled. Returns
 * zero on success, or a stage-specific error for startup to record. */
uint32_t hal_semc_imx_init(void);
