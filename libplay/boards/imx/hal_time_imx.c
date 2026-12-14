/* SPDX-License-Identifier: MIT */
/* GPT1 timebase for Play RT and Play+: 24 MHz, 32 kHz, or IPG fallback. */
#include "hal_time_imx.h"
#include "hal_time_rate.h"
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
#define GPT_RUN_32K ((4u << 6) | (1u << 9) | (1u << 1) | 1u)
#define CCM_BASE 0x400fc000u
#define ANALOG_BASE 0x400d8000u
#define DWT_DEMCR (*(volatile uint32_t *)(uintptr_t)0xe000edfcu)
#define DWT_CTRL (*(volatile uint32_t *)(uintptr_t)0xe0001000u)
#define DWT_CYCCNT (*(volatile uint32_t *)(uintptr_t)0xe0001004u)

static uint32_t previous_ticks;
static uint32_t fractional_ticks;
static uint64_t elapsed_us;
static uint32_t core_cycles_per_us;
static uint32_t raw_cycles_per_us;
static uint32_t core_hz;
static uint32_t previous_cycles;
static uint32_t fractional_cycles;
static uint32_t gpt_hz;
static uint32_t calibration_error;

static uint32_t read32(uint32_t address)
{
    return *(volatile uint32_t *)(uintptr_t)address;
}

static uint32_t ahb_clock_hz(uint32_t cbcdr)
{
    uint32_t cbcmr = read32(CCM_BASE + 0x18u);
    uint32_t pll2 = 24000000u * ((read32(ANALOG_BASE + 0x30u) & 1u) ? 22u : 20u);
    uint32_t periph;
    if (cbcdr & (1u << 25)) {
        switch ((cbcmr >> 12) & 3u) {
        case 0u: periph = 24000000u *
            ((read32(ANALOG_BASE + 0x10u) & 1u) ? 22u : 20u); break;
        case 1u: periph = 24000000u; break;
        case 2u: periph = pll2; break;
        default: return 0u;
        }
        periph /= ((cbcdr >> 27) & 7u) + 1u;
    } else {
        switch ((cbcmr >> 18) & 3u) {
        case 0u: periph = pll2; break;
        case 1u:
        case 2u: {
            uint32_t pfd = read32(ANALOG_BASE + 0x100u);
            uint32_t frac = (cbcmr & (1u << 18)) ?
                ((pfd >> 16) & 0x3fu) : (pfd & 0x3fu);
            if (frac == 0u) return 0u;
            periph = (uint32_t)((uint64_t)pll2 * 18u / frac);
            break;
        }
        default:
            periph = 12000000u * (read32(ANALOG_BASE) & 0x7fu) /
                     ((read32(CCM_BASE + 0x10u) & 7u) + 1u);
            break;
        }
    }
    return periph / (((cbcdr >> 10) & 7u) + 1u);
}

static uint32_t ipg_clock_hz(void)
{
    uint32_t cbcdr = read32(CCM_BASE + 0x14u);
    return ahb_clock_hz(cbcdr) / (((cbcdr >> 8) & 3u) + 1u);
}

/* Decode the nominal core clock independently of DWT/GPT.
 * Avoid reporting a PLL multiplier for a bypassed source. */
uint32_t hal_time_imx_configured_hz(void)
{
    uint32_t cbcdr = read32(CCM_BASE + 0x14u);
    uint32_t cbcmr = read32(CCM_BASE + 0x18u);
    uint32_t pll = ANALOG_BASE + 0x30u;
    if (cbcdr & (1u << 25)) {
        switch ((cbcmr >> 12) & 3u) {
        case 0u: pll = ANALOG_BASE + 0x10u; break;
        case 1u: return ahb_clock_hz(cbcdr);
        case 2u: break;
        default: return 0u;
        }
    } else if (((cbcmr >> 18) & 3u) == 3u) {
        pll = ANALOG_BASE;
    }
    if (read32(pll) & (1u << 16)) return 0u;
    return ahb_clock_hz(cbcdr);
}

const char *hal_time_imx_reference(void)
{
    if (!gpt_hz) return "--";
    if (gpt_hz == 24000000u) return "24M";
    if (gpt_hz == 32768u) return "32K";
    return "IPG";
}

static volatile uint32_t *gpt(uint32_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(GPT1_BASE + offset);
}

static void start_gpt(uint32_t control, uint32_t divider)
{
    *gpt(GPT_CR) = 0u;
    *gpt(GPT_IR) = 0u;
    *gpt(GPT_CR) = GPT_SWR;
    for (uint32_t i = 0u; i < 100000u && (*gpt(GPT_CR) & GPT_SWR); ++i) { }
    *gpt(GPT_SR) = 0x3fu; /* write one to clear all six flags */
    *gpt(GPT_PR) = divider - 1u;
    *gpt(GPT_CR) = control;
}

static void init_timebase(int prefer_32k)
{
    *(volatile uint32_t *)(uintptr_t)0x400fc06cu |= 0x00f00000u;
    start_gpt(GPT_RUN, 1u);
    gpt_hz = 24000000u;
    uint32_t initial = *gpt(GPT_CNT);
    for (volatile uint32_t i = 0u; i < 100000u; ++i) { }
    int oscillator_stopped = prefer_32k || *gpt(GPT_CNT) == initial;
#if defined(LIBPLAY_TIME_FORCE_IPG) || defined(LIBPLAY_TIME_FORCE_32K)
    oscillator_stopped = 1;
#endif
    if (oscillator_stopped) {
#if !defined(LIBPLAY_TIME_FORCE_IPG)
        /* Play+ hardware counts on this independent source even when its
         * 24 MHz GPT input is stopped and its IPG rate is unexpectedly low. */
        start_gpt(GPT_RUN_32K, 1u);
        gpt_hz = 32768u;
        initial = *gpt(GPT_CNT);
        for (volatile uint32_t i = 0u; i < 100000u; ++i) { }
        oscillator_stopped = *gpt(GPT_CNT) == initial;
#endif
    }
    if (oscillator_stopped) {
        uint32_t ipg_hz = ipg_clock_hz();
        uint32_t divider = (ipg_hz + 500000u) / 1000000u;
        if (divider >= 1u && divider <= 4096u) {
            start_gpt((1u << 6) | (1u << 9) | (1u << 1) | 1u,
                      divider);
            gpt_hz = ipg_hz / divider;
        } else {
            gpt_hz = 0u;
        }
    }
    previous_ticks = *gpt(GPT_CNT);
    fractional_ticks = 0u;
    elapsed_us = 0u;
    core_cycles_per_us = 0u;
    raw_cycles_per_us = 0u;
    core_hz = 0u;
    calibration_error = 0u;
    DWT_DEMCR |= 1u << 24;
    DWT_CTRL |= 1u;
    previous_cycles = DWT_CYCCNT;
    fractional_cycles = 0u;
}

void hal_time_imx_init(void) { init_timebase(0); }

/* After switching to 600 MHz the nominal 24 MHz input can advance yet
 * produce a calibration above 1200 MHz. Use the independent 32K source. */
void hal_time_imx_init_32k(void) { init_timebase(1); }

uint64_t hal_micros(void)
{
    uint32_t primask;
    __asm volatile ("mrs %0, primask\n cpsid i" : "=r"(primask) :: "memory");
    uint32_t ticks = *gpt(GPT_CNT);
    uint32_t delta = ticks - previous_ticks;
    previous_ticks = ticks;
    if (gpt_hz == 32768u && core_hz != 0u) {
        uint32_t cycles = DWT_CYCCNT;
        uint32_t delta_cycles = cycles - previous_cycles;
        previous_cycles = cycles;
        uint64_t scaled = (uint64_t)delta_cycles * 1000000u +
                          fractional_cycles;
        elapsed_us += scaled / core_hz;
        fractional_cycles = (uint32_t)(scaled % core_hz);
    } else if (gpt_hz == 24000000u) {
        elapsed_us += delta / 24u;
        fractional_ticks += delta % 24u;
        if (fractional_ticks >= 24u) {
            fractional_ticks -= 24u;
            elapsed_us++;
        }
    } else if (gpt_hz == 1000000u) {
        elapsed_us += delta;
    } else if (gpt_hz != 0u) {
        uint64_t scaled = (uint64_t)delta * 1000000u + fractional_ticks;
        elapsed_us += scaled / gpt_hz;
        fractional_ticks = (uint32_t)(scaled % gpt_hz);
    }
    uint64_t result = elapsed_us;
    __asm volatile ("msr primask, %0" :: "r"(primask) : "memory");
    return result;
}

uint32_t hal_millis(void) { return (uint32_t)(hal_micros() / 1000u); }

uint32_t hal_time_imx_calibrate_cycles_per_us(void)
{
    calibration_error = 0u;
    if (gpt_hz < 30000u) {
        calibration_error = 1u;
        return 0u;
    }
    uint32_t start_ticks = *gpt(GPT_CNT);
    uint32_t start_cycles = DWT_CYCCNT;
    uint32_t delta_ticks = 0u;
    for (uint32_t tries = 0u; tries < 100000000u; ++tries) {
        delta_ticks = *gpt(GPT_CNT) - start_ticks;
        if (delta_ticks >= gpt_hz / (gpt_hz == 32768u ? 10u : 100u)) break;
    }
    if (delta_ticks < gpt_hz / (gpt_hz == 32768u ? 10u : 100u)) {
        calibration_error = 2u;
        return 0u;
    }
    uint32_t delta_cycles = DWT_CYCCNT - start_cycles;
    uint32_t measured_hz = (uint32_t)(((uint64_t)delta_cycles * gpt_hz +
                                       delta_ticks / 2u) / delta_ticks);
    uint32_t measured = (measured_hz + 500000u) / 1000000u;
    if (measured < 24u || measured > 1200u) {
        calibration_error = measured < 24u ? 3u : 4u;
        return 0u;
    }
    raw_cycles_per_us = measured;
    uint32_t selected_hz = hal_time_select_hz(gpt_hz, measured_hz,
        gpt_hz == 32768u ? hal_time_imx_configured_hz() : 0u);
    core_cycles_per_us = (selected_hz + 500000u) / 1000000u;
    if (gpt_hz == 32768u) {
        uint32_t ticks = *gpt(GPT_CNT);
        uint32_t delta = ticks - previous_ticks;
        uint64_t scaled = (uint64_t)delta * 1000000u + fractional_ticks;
        elapsed_us += scaled / gpt_hz;
        fractional_ticks = (uint32_t)(scaled % gpt_hz);
        previous_ticks = ticks;
        core_hz = selected_hz;
        previous_cycles = DWT_CYCCNT;
        fractional_cycles = 0u;
    }
    return core_cycles_per_us;
}

uint32_t hal_time_imx_raw_cycles_per_us(void) { return raw_cycles_per_us; }
uint32_t hal_time_imx_cycles_per_us(void) { return core_cycles_per_us; }
uint32_t hal_time_imx_calibration_error(void) { return calibration_error; }
