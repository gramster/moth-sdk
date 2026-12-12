/* SPDX-License-Identifier: MIT */
/* GPT1 24 MHz reference timebase for Play RT and Play+. */
#include "hal_time_imx.h"
#include "hal_timer.h"
#include "play_hal.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this driver"
#endif

#define GPT1_BASE 0x401ec000u
#define GPT_CR 0x00u
#define GPT_PR 0x04u
#define GPT_SR 0x08u
#define GPT_IR 0x0cu
#define GPT_CNT 0x24u
#define GPT_SWR (1u << 15)
#define GPT_RUN ((5u << 6) | (1u << 10) | (1u << 9) | (1u << 1) | 1u)
#define DWT_DEMCR (*(volatile uint32_t *)(uintptr_t)0xe000edfcu)
#define DWT_CTRL (*(volatile uint32_t *)(uintptr_t)0xe0001000u)
#define DWT_CYCCNT (*(volatile uint32_t *)(uintptr_t)0xe0001004u)

static uint32_t previous_ticks;
static uint32_t fractional_ticks;
static uint64_t elapsed_us;
static uint32_t core_cycles_per_us;

static volatile uint32_t *gpt(uint32_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(GPT1_BASE + offset);
}

void hal_time_imx_init(void)
{
    *(volatile uint32_t *)(uintptr_t)0x400fc06cu |= 0x00f00000u;
    *gpt(GPT_CR) = 0u;
    *gpt(GPT_IR) = 0u;
    *gpt(GPT_CR) = GPT_SWR;
    for (uint32_t i = 0u; i < 100000u && (*gpt(GPT_CR) & GPT_SWR); ++i) { }
    *gpt(GPT_SR) = 0x3fu; /* write one to clear all six flags */
    *gpt(GPT_PR) = 0u;
    *gpt(GPT_CR) = GPT_RUN;
    previous_ticks = *gpt(GPT_CNT);
    fractional_ticks = 0u;
    elapsed_us = 0u;
    core_cycles_per_us = 0u;
    DWT_DEMCR |= 1u << 24;
    DWT_CTRL |= 1u;
}

uint64_t hal_micros(void)
{
    uint32_t primask;
    __asm volatile ("mrs %0, primask\n cpsid i" : "=r"(primask) :: "memory");
    uint32_t ticks = *gpt(GPT_CNT);
    uint32_t delta = ticks - previous_ticks;
    previous_ticks = ticks;
    elapsed_us += delta / 24u;
    fractional_ticks += delta % 24u;
    if (fractional_ticks >= 24u) {
        fractional_ticks -= 24u;
        elapsed_us++;
    }
    uint64_t result = elapsed_us;
    __asm volatile ("msr primask, %0" :: "r"(primask) : "memory");
    return result;
}

uint32_t hal_millis(void) { return (uint32_t)(hal_micros() / 1000u); }

uint32_t hal_time_imx_calibrate_cycles_per_us(void)
{
    uint32_t start_ticks = *gpt(GPT_CNT);
    uint32_t start_cycles = DWT_CYCCNT;
    uint32_t delta_ticks = 0u;
    for (uint32_t tries = 0u; tries < 100000000u; ++tries) {
        delta_ticks = *gpt(GPT_CNT) - start_ticks;
        if (delta_ticks >= 240000u) break;
    }
    if (delta_ticks < 240000u) return 0u;
    uint32_t delta_cycles = DWT_CYCCNT - start_cycles;
    uint32_t measured = (uint32_t)(((uint64_t)delta_cycles * 24u +
                                    delta_ticks / 2u) / delta_ticks);
    if (measured < 24u || measured > 1200u) return 0u;
    core_cycles_per_us = measured;
    return measured;
}

uint32_t hal_time_imx_cycles_per_us(void) { return core_cycles_per_us; }
