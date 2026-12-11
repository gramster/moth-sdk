/* SPDX-License-Identifier: MIT */
/* Stock RT/Play+ LED frame encoder. Channel order is the order sent on the
 * wire; physical RGB assignment has not been verified. */
#pragma once

#include <stdint.h>

#define HAL_LED_IMX_ENTRIES 161u
#define HAL_LED_IMX_ENTRY_BYTES 48u
#define HAL_LED_IMX_FRAME_BYTES (HAL_LED_IMX_ENTRIES * HAL_LED_IMX_ENTRY_BYTES)

/* Encode 161 three-channel values into the LPSPI4 TX buffer. The three input
 * bytes of each entry are in wire order. Caller supplies 7728 output bytes. */
void hal_led_frame_imx_encode(uint8_t *wire, const uint8_t *channels);
