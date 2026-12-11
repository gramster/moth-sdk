/* SPDX-License-Identifier: MIT */
/* 1 kHz application input tick on the measured Cortex-M7 core clock. */
#include "hal_time_imx.h"
#include "play_hal.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this driver"
#endif

#define SYST_CSR (*(volatile uint32_t *)(uintptr_t)0xe000e010u)
#define SYST_RVR (*(volatile uint32_t *)(uintptr_t)0xe000e014u)
#define SYST_CVR (*(volatile uint32_t *)(uintptr_t)0xe000e018u)
#define SHPR3 (*(volatile uint32_t *)(uintptr_t)0xe000ed20u)

void hal_systick_init(void)
{
    uint32_t cycles_per_us = hal_time_imx_cycles_per_us();
    if (cycles_per_us < 24u || cycles_per_us > 1200u) return;
    SYST_CSR = 0u;
    SYST_RVR = cycles_per_us * 1000u - 1u;
    SYST_CVR = 0u;
    SHPR3 = (SHPR3 & 0x00ffffffu) | 0x20000000u;
    SYST_CSR = 7u; /* ENABLE | TICKINT | core clock */
    __asm volatile ("cpsie i" ::: "memory");
}

void SysTick_Handler(void)
{
    uint32_t start = HAL_DWT_CYCCNT;
    hal_input_tick();
    hal_irq_cost_add(HAL_IRQ_SYSTICK, HAL_DWT_CYCCNT - start);
}
