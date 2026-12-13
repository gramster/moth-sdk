/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* The fallback 32K oscillator can bias DWT calibration. Prefer the nominal
 * clock tree rate only when it agrees within 20% of the independent check.
 * This allows the observed 465/489 vs 528 MHz while rejecting gross divider
 * errors. Keep full Hz for DWT timekeeping, round only for cycle budgets. */
static inline uint32_t hal_time_select_hz(uint32_t reference_hz,
                                          uint32_t measured_hz,
                                          uint32_t configured_hz)
{
    if (reference_hz != 32768u || configured_hz < 24000000u ||
        configured_hz > 1200000000u)
        return measured_hz;
    uint32_t difference = configured_hz > measured_hz ?
        configured_hz - measured_hz : measured_hz - configured_hz;
    return difference <= measured_hz / 5u ? configured_hz : measured_hz;
}
