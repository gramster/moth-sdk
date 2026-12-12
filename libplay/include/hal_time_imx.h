/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* GPT1 uses the 24 MHz oscillator where available, otherwise the 32 kHz
 * reference, with prescaled IPG as a last fallback. The 32 kHz path uses
 * DWT for microsecond resolution after calibration; poll at least once
 * per DWT wrap interval (about 8 seconds at a 500 MHz core clock). */
void hal_time_imx_init(void);

/* Measure DWT core cycles against 10 ms of GPT1 reference ticks. Returns
 * cycles per microsecond, or zero when the reference counter does not run. */
uint32_t hal_time_imx_calibrate_cycles_per_us(void);
uint32_t hal_time_imx_cycles_per_us(void);
/* Diagnostic reason for the last zero calibration result: 1 = no usable
 * reference, 2 = too few GPT ticks, 3 = core rate too low, 4 = too high. */
uint32_t hal_time_imx_calibration_error(void);
