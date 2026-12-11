/* SPDX-License-Identifier: MIT */
/* Play RT/Play+ IRQ cost counters using the core DWT cycle counter. */
#include "play_hal.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select a Play M7 board for IRQ diagnostics"
#endif

typedef struct {
    volatile uint32_t count, sum, max;
    uint32_t last_count, last_ms, rate;
} irq_cost_rec_t;

static irq_cost_rec_t irq_cost[HAL_IRQ_COUNT];

void hal_irq_cost_add(uint32_t id, uint32_t cycles)
{
    if (id >= HAL_IRQ_COUNT) return;
    irq_cost_rec_t *r = &irq_cost[id];
    r->count++;
    r->sum += cycles;
    if (cycles > r->max) r->max = cycles;
}

void hal_irq_cost_get(uint32_t id, hal_irq_cost_t *out)
{
    if (id >= HAL_IRQ_COUNT || !out) return;
    irq_cost_rec_t *r = &irq_cost[id];
    uint32_t now = hal_millis();
    uint32_t elapsed = now - r->last_ms;
    if (elapsed >= 500u) {
        r->rate = ((r->count - r->last_count) * 1000u) / elapsed;
        r->last_count = r->count;
        r->last_ms = now;
    }
    out->count = r->count;
    out->rate = r->rate;
    out->sum = r->sum;
    out->mean = r->count ? r->sum / r->count : 0u;
    out->max = r->max;
}

static void reset_one(uint32_t id, uint32_t now)
{
    irq_cost_rec_t *r = &irq_cost[id];
    r->count = r->sum = r->max = 0u;
    r->last_count = 0u;
    r->last_ms = now;
    r->rate = 0u;
}

void hal_irq_cost_reset(void)
{
    uint32_t now = hal_millis();
    for (uint32_t id = 0u; id < HAL_IRQ_COUNT; ++id) reset_one(id, now);
}

void hal_systick_cost(uint32_t *mean, uint32_t *max, uint32_t *n)
{
    hal_irq_cost_t cost;
    hal_irq_cost_get(HAL_IRQ_SYSTICK, &cost);
    if (mean) *mean = cost.mean;
    if (max) *max = cost.max;
    if (n) *n = cost.count;
}

void hal_systick_cost_reset(void)
{
    reset_one(HAL_IRQ_SYSTICK, hal_millis());
}
