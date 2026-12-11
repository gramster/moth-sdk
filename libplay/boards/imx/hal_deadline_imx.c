/* SPDX-License-Identifier: MIT */
/* Interrupt-independent DWT deadlines for Play RT and Play+. */
#include "hal_cpu.h"
#include "hal_timer.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select a Play M7 board for the deadline backend"
#endif

uint32_t hal_timer_cycles(void)
{
    return hal_cpu_cycles();
}

void hal_deadline_start(hal_deadline_t *d, uint32_t timeout_us)
{
    if (!d) return;
    uint32_t rate = hal_cpu_cycles_per_us();
    uint64_t cycles = (uint64_t)timeout_us * rate;
    if (cycles > 0x7fffffffu) cycles = 0x7fffffffu;
    d->start = hal_cpu_cycles();
    d->cycles = (uint32_t)cycles;
}

int hal_deadline_expired(const hal_deadline_t *d)
{
    return !d || (uint32_t)(hal_cpu_cycles() - d->start) >= d->cycles;
}

uint32_t hal_deadline_elapsed_us(const hal_deadline_t *d)
{
    if (!d) return 0u;
    uint32_t rate = hal_cpu_cycles_per_us();
    return rate ? (uint32_t)(hal_cpu_cycles() - d->start) / rate : 0u;
}
