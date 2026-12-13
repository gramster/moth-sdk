/* SPDX-License-Identifier: MIT */
/* The K66 SDK does not yet expose a software-controlled power latch. */
#include "play_hal.h"
int hal_power_button_id(void) { return -1; }
int hal_power_off(void) { return -1; }
