/* SPDX-License-Identifier: MIT */
/* M7 data policy for the two SDRAM banks and the dedicated OCRAM DMA pool.
 * Call only after SEMC startup and SDRAM zeroing, before any DMA is active. */
#include <stdint.h>
#include "hal_cache_imx.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select a Play M7 board"
#endif

#define SCB_CCR     0xe000ed14u
#define SCB_CCSIDR  0xe000ed80u
#define SCB_CSSELR  0xe000ed84u
#define SCB_ICIALLU 0xe000ef50u
#define SCB_DCISW   0xe000ef60u
#define MPU_TYPE    0xe000ed90u
#define MPU_CTRL    0xe000ed94u
#define MPU_RNR     0xe000ed98u
#define MPU_RBAR    0xe000ed9cu
#define MPU_RASR    0xe000eda0u

/* 32 MiB SDRAM: normal, full access, write-back cacheable. 32 KiB OCRAM:
 * normal non-cacheable, full access, no execution.  The rest of the address
 * space keeps the Cortex-M7 default privileged map. */
#define SDRAM_RASR ((3u << 24) | (1u << 17) | (1u << 16) | (24u << 1) | 1u)
#define DMA_RASR   ((1u << 28) | (3u << 24) | (1u << 19) | (14u << 1) | 1u)

static volatile uint32_t *reg(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}

volatile uint8_t hal_cache_imx_dma_window_active;

static void barrier(void)
{
    __asm volatile("dsb 0xf\n isb 0xf" ::: "memory");
}

int hal_cache_imx_enable_icache_only(void)
{
    /* No MPU change or D-cache: this isolates XIP instruction fetch from
     * the data-coherency policy that regressed on physical Play RT. */
    *reg(SCB_CCR) &= ~(1u << 17);
    barrier();
    *reg(SCB_ICIALLU) = 0u;
    barrier();
    *reg(SCB_CCR) |= 1u << 17;
    barrier();
    return 0;
}

int hal_cache_imx_enable(void)
{
    /* SEMC setup rejects a live D-cache. Do not discard dirty data if a
     * caller violates the startup ordering. */
    if (*reg(SCB_CCR) & (1u << 16)) return -1;
    uint32_t regions = (*reg(MPU_TYPE) >> 8) & 0xffu;
    if (regions < 2u) return -2;

    *reg(SCB_CCR) &= ~(1u << 17); /* instruction cache */
    barrier();
    *reg(MPU_CTRL) = 0u;
    barrier();
    for (uint32_t i = 0u; i < regions; ++i) {
        *reg(MPU_RNR) = i;
        *reg(MPU_RASR) = 0u;
    }
    *reg(MPU_RNR) = 0u;
    *reg(MPU_RBAR) = 0x80000000u;
    *reg(MPU_RASR) = SDRAM_RASR;
    *reg(MPU_RNR) = 1u;
    *reg(MPU_RBAR) = 0x20200000u;
    *reg(MPU_RASR) = DMA_RASR;
    *reg(MPU_CTRL) = 5u; /* ENABLE | PRIVDEFENA */
    barrier();

    *reg(SCB_CSSELR) = 0u; /* level 1 data cache */
    barrier();
    uint32_t id = *reg(SCB_CCSIDR);
    uint32_t sets = (id >> 13) & 0x7fffu;
    uint32_t ways = (id >> 3) & 0x3ffu;
    if (ways > 3u) return -3; /* DCISW has a two-bit way selector */
    for (uint32_t set = 0u; set <= sets; ++set)
        for (uint32_t way = 0u; way <= ways; ++way)
            *reg(SCB_DCISW) = (set << 5) | (way << 30);
    barrier();
    *reg(SCB_CCR) |= 1u << 16;
    barrier();
    *reg(SCB_ICIALLU) = 0u;
    barrier();
    *reg(SCB_CCR) |= 1u << 17;
    barrier();
    hal_cache_imx_dma_window_active = 1u;
    return 0;
}
