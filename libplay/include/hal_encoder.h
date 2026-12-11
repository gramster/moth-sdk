/* SPDX-License-Identifier: MIT */
/* libplay: hal_encoder -- the main rotary encoder.
 *
 * K66 reads PTA12/PTA13; RT/Plus read ENC1 through XBARA1.
 * Public API: hal_encoder_init(), hal_encoder_reset(), hal_encoder_poll(),
 *             hal_encoder_detents(), hal_encoder_direction(),
 *             hal_encoder_raw()
 */
#pragma once

#include <stdint.h>

/* Delta-filter threshold shared with the 15-knob scan (hal_knobs15.c). */
#define HAL_ENCODER_THRESHOLD_SHIFT 6

void hal_encoder_init(void);
void hal_encoder_reset(void);

/* Returns -1/0/+1 detents since the previous call. */
int hal_encoder_poll(void);
int hal_encoder_detents(void);
int hal_encoder_direction(void);
uint16_t hal_encoder_raw(int axis);       /* K66: A/B pin; RT/Plus: count low/high */
