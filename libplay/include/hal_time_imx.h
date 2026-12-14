/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* GPT1 uses the 24 MHz oscillator where available, otherwise the 32 kHz
 * reference, with prescaled IPG as a last fallback. The 32 kHz path uses
 * DWT for microsecond resolution after calibration; poll at least once
 * per DWT wrap interval (about 8 seconds at a 500 MHz core clock). */
void hal_time_imx_init(void);
/* Prefer 32K after changing the core clock. Retain the IPG fallback. */
void hal_time_imx_init_32k(void);

/* Measure DWT against GPT1 for 10 ms (100 ms with the 32K fallback).
 * Returns the selected cycles/us, or zero on failure. With 32K the clock
 * tree supplies the rate if consistent with the raw measurement. */
uint32_t hal_time_imx_calibrate_cycles_per_us(void);
uint32_t hal_time_imx_cycles_per_us(void);
uint32_t hal_time_imx_raw_cycles_per_us(void);
/* Diagnostic reason for the last zero calibration result: 1 = no usable
 * reference, 2 = too few GPT ticks, 3 = core rate too low, 4 = too high. */
uint32_t hal_time_imx_calibration_error(void);

/* Nominal core Hz from the clock tree (zero if unknown), and the GPT
 * calibration source. These read-only diagnostics do not retune clocks. */
uint32_t hal_time_imx_configured_hz(void);
const char *hal_time_imx_reference(void);
