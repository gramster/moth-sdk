/* SPDX-License-Identifier: MIT */
/* hal_buttons_mux.h -- the 12 mux buttons, Play+ direct input, and knob mux. */
#pragma once
#include <stdint.h>

/* One owner for the PTA25..PTA28 mux.  hal_buttons_mux_poll() is called from
 * the 1 ms tick and pipelines the 12 button channels and 15 knob slots. */
void hal_buttons_mux_init(void);
int  hal_buttons_mux_poll(void);   /* number of button changes pushed */

/* Play+ also reports the separate active-high GPIO1_IO20 as channel 12
 * (HAL_EV_BUTTON id 20). Its physical label is not yet established. */
#define HAL_BUTTON_DIRECT12_ID 20u
const char *hal_buttons_mux_name(int channel);  /* 0..11, plus 12 on Play+ */

/* Non-blocking ADC retry count (should stay 0). */
uint32_t hal_buttons_mux_adc_timeouts(void);
uint32_t hal_buttons_mux_direct_events(void); /* Play+ direct input edges */

/* Interactive settle check (not for the tick): pause the pipeline, select one
 * code, wait for the mux to settle, take one blocking reference read, then
 * restart the pipeline.  *pipelined is the last pipeline raw value for the
 * same slot/axis.  Returns 0 on success. */
int hal_buttons_mux_settle_read(uint8_t code, int axis,
                                uint16_t *pipelined, uint16_t *settled);
