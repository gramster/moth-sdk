/* SPDX-License-Identifier: MIT */
/* hal_buttons_mux.h -- the 12 mux buttons, Play+ direct input, and knob mux. */
#pragma once
#include <stdint.h>

/* One owner for the four-bit control mux. hal_buttons_mux_poll() is called
 * from the 1 ms tick and pipelines 12 buttons and 15 knob slots. */
void hal_buttons_mux_init(void);
int  hal_buttons_mux_poll(void);   /* number of button changes pushed */

/* Play+ also reports the separate active-high GPIO1_IO20 as channel 12
 * (HAL_EV_BUTTON id 20). Its physical label is not yet established. */
const char *hal_buttons_mux_name(int channel);  /* 0..11, plus 12 on Play+ */

/* Non-blocking ADC retry count (should stay 0). */
uint32_t hal_buttons_mux_adc_timeouts(void);
uint32_t hal_buttons_mux_direct_events(void); /* Play+ direct input edges */
/* RT/Plus: times a mux select output's DR/GDIR did not match its requested
 * state after a scan tick. Bit order is code bits 0..3. K66 returns zero. */
uint32_t hal_buttons_mux_select_mismatches(unsigned bit);

/* Interactive settle check (not for the tick): pause the pipeline, select one
 * code, wait for the mux to settle, take one blocking reference read, then
 * restart the pipeline.  *pipelined is the last pipeline raw value for the
 * same slot/axis.  Returns 0 on success. */
int hal_buttons_mux_settle_read(uint8_t code, int axis,
                                uint16_t *pipelined, uint16_t *settled);
