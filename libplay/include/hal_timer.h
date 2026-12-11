/* SPDX-License-Identifier: MIT */
/* libplay: application timebase.
 * K66 PIT0 provides an optional 10 kHz callback. All boards provide the
 * free-running DWT cycle counter, microseconds and deadline helpers after
 * their HAL clocks have been initialized.
 */
#pragma once

#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
void hal_timer_init(void);
void hal_timer_set_callback(void (*cb)(void));
uint32_t hal_timer_ticks(void);
#endif
uint32_t hal_timer_cycles(void);
uint64_t hal_micros(void);

/* Interrupt-independent deadline on DWT_CYCCNT. Timeouts up to 3 s are safe
 * on all current Play boards; unsigned subtraction handles one wrap. */
typedef struct {
    uint32_t start;
    uint32_t cycles;
} hal_deadline_t;

void     hal_deadline_start(hal_deadline_t *d, uint32_t timeout_us);
int      hal_deadline_expired(const hal_deadline_t *d);
uint32_t hal_deadline_elapsed_us(const hal_deadline_t *d);
