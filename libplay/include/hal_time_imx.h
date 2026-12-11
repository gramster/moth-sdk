/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* GPT1 runs from the 24 MHz crystal on Play RT and Play+. Initialize once
 * before using hal_millis()/hal_micros(); poll at least once per 178 seconds
 * to preserve the 32-bit GPT wrap count. */
void hal_time_imx_init(void);

/* Measure DWT core cycles against 10 ms of GPT1 crystal ticks. Returns
 * cycles per microsecond, or zero when the reference counter does not run. */
uint32_t hal_time_imx_calibrate_cycles_per_us(void);
uint32_t hal_time_imx_cycles_per_us(void);
