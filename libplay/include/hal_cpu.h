/* SPDX-License-Identifier: MIT */
/* CPU instrumentation and floating-point exception setup used by apps. */
#pragma once
#include <stdint.h>

#ifdef SIM_BUILD
extern uint32_t g_sim_dwt;
extern uint32_t g_sim_fpccr;
static inline void hal_cpu_cycle_counter_start(void) { g_sim_dwt = 1u; }
static inline uint32_t hal_cpu_cycles(void) { return g_sim_dwt; }
static inline uint32_t hal_cpu_cycles_per_us(void) { return 180u; }
static inline void hal_cpu_fp_lazy_enable(void)
{
    g_sim_fpccr |= (1u << 31) | (1u << 30);
}
static inline void hal_cpu_fp_default_mode(void) { }
#else
/* Valid after the platform HAL has initialized its clock and timebase.
 * Returns zero if an M7 clock measurement has not completed. */
uint32_t hal_cpu_cycles_per_us(void);
static inline volatile uint32_t *hal_cpu_reg(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}
static inline void hal_cpu_cycle_counter_start(void)
{
    *hal_cpu_reg(0xe000edfcu) |= 1u << 24; /* DEMCR.TRCENA */
    *hal_cpu_reg(0xe0001004u) = 0u;        /* DWT_CYCCNT */
    *hal_cpu_reg(0xe0001000u) |= 1u;       /* DWT_CTRL.CYCCNTENA */
}
static inline uint32_t hal_cpu_cycles(void)
{
    return *hal_cpu_reg(0xe0001004u);
}
static inline void hal_cpu_fp_lazy_enable(void)
{
    *hal_cpu_reg(0xe000ef34u) |= (1u << 31) | (1u << 30); /* FPCCR */
}
static inline void hal_cpu_fp_default_mode(void)
{
    *hal_cpu_reg(0xe000ef3cu) |= (1u << 24) | (1u << 25); /* FPDSCR */
}
#endif
