/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* Prepare the stock-derived 96 MHz SEMC root on Play RT and Play+.
 * Call during early startup, before external RAM or DMA is in use.
 * Returns zero on success; nonzero means startup must stop before SDRAM use.
 * The function refuses PLL/root changes that would affect FlexSPI XIP. */
uint32_t hal_clock_imx_prepare_semc(void);
