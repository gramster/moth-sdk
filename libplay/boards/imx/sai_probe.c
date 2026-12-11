/* SPDX-License-Identifier: MIT */
/* Exercise the public SAI1 DMA ring on both M7 PlayEmu boards. */
#include "hal_board.h"
#include "hal_sai_imx.h"
#include <stdint.h>

static int16_t ring[512] __attribute__((section(".dma.buffer"), aligned(32)));
static volatile uint32_t refills;

static void refill(int16_t *half, uint32_t frames, void *context)
{
    (void)context;
    for (uint32_t i = 0u; i < frames * 2u; ++i) half[i] = 0;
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
        if (refills >= 4u) {
            hal_sai_imx_snapshot(&state);
            marker[5] = state.half_irqs;
            marker[6] = state.major_irqs;
            marker[7] = state.errors;
            marker[8] = refills;
            marker[4] = state.running && state.half_irqs >= 2u &&
                        state.major_irqs >= 2u && !state.errors ?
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
