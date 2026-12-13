/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* Play RT / Play+ SAI1 stereo output. The caller owns a 32-byte-aligned,
 * DMA-accessible ring of two halves and fills both before start. Each half
 * has 32..256 frames, in multiples of eight for cache-line boundaries.
 * Refill is called from DMA IRQ for the half no longer being transmitted. */
typedef void (*hal_sai_imx_refill_fn)(int16_t *half, uint32_t frames,
                                      void *context);
typedef void (*hal_sai_imx_error_fn)(uint32_t code, void *context);
typedef struct {
    uint32_t running;
    uint32_t half_irqs;
    uint32_t major_irqs;
    uint32_t errors;
    uint32_t last_error;
    /* Lifetime diagnostics survive a watchdog audio restart. */
    uint32_t total_errors;
    uint32_t total_late_refills;
    uint32_t last_error_total;
} hal_sai_imx_status_t;

int hal_sai_imx_init(void);
int hal_sai_imx_dma_start(int16_t *ring, uint32_t frames_per_half,
                          hal_sai_imx_refill_fn refill,
                          hal_sai_imx_error_fn error, void *context);
void hal_sai_imx_stop(void);
void hal_sai_imx_snapshot(hal_sai_imx_status_t *out);
void hal_sai_imx_dma_irq(void);
void hal_sai_imx_dma_error_irq(void);
void hal_sai_imx_cache_clean(const void *address, uint32_t bytes);
