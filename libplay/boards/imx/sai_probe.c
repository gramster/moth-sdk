/* SPDX-License-Identifier: MIT */
/* Exercise the public SAI1 DMA ring on both M7 PlayEmu boards. */
#include "hal_board.h"
#include "hal_sai_imx.h"
#include <stdint.h>

static int16_t ring[512] __attribute__((section(".dma.buffer"), aligned(32)));
static volatile uint32_t refills;
static volatile uint32_t wrapped, detected;
static uint32_t late_before;

static void refill(int16_t *half, uint32_t frames, void *context)
{
    (void)context;
    for (uint32_t i = 0u; i < frames * 2u; ++i) half[i] = 0;
    if (refills == 1u) {
        hal_sai_imx_status_t state;
        hal_sai_imx_snapshot(&state);
        late_before = state.total_late_refills;
        /* Force an entire ring to pass while the IRQ is active. The DMA
         * source will be back in the starting half when we return. */
        volatile uint32_t *source = (volatile uint32_t *)0x400e9000u;
        uint32_t middle = (uint32_t)(uintptr_t)&ring[256];
        uint32_t first = *source < middle;
        uint32_t opposite = 0;
        for (unsigned i = 0; i < 1000000u; ++i) {
            if ((*source < middle) != first) opposite = 1;
            else if (opposite) {
                wrapped = 1;
                break;
            }
        }
    } else if (refills == 2u) {
        hal_sai_imx_status_t state;
        hal_sai_imx_snapshot(&state);
        detected = state.total_late_refills - late_before;
    }
    refills++;
}

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *board = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = board->id;
    marker[2] = board->app_origin;
    marker[3] = board->ext_ram_base;
    marker[4] = 0u;
    int rc = hal_sai_imx_dma_start(ring, 128u, refill, 0, 0);
    marker[5] = (uint32_t)rc;
    if (rc != 0) { marker[4] = 0xbad00000u | (uint32_t)(-rc); for (;;) { } }
    for (uint32_t tries = 0u; tries < 100000000u; ++tries) {
        hal_sai_imx_status_t state;
        hal_sai_imx_snapshot(&state);
        if (refills >= 6u) {
            hal_sai_imx_snapshot(&state);
            marker[5] = state.half_irqs;
            marker[6] = state.major_irqs;
            marker[7] = state.errors;
            marker[8] = refills;
            marker[9] = wrapped;
            marker[10] = detected;
            marker[4] = wrapped && detected == 1u && state.running &&
                        state.half_irqs >= 2u && state.major_irqs >= 2u && !state.errors ?
                        0x53414921u : 0xbad00001u; /* SAI! */
            break;
        }
        if (state.errors) {
            marker[4] = 0xbad00002u;
            marker[7] = state.last_error;
            break;
        }
    }
    for (;;) { }
}
