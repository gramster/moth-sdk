/* SPDX-License-Identifier: MIT */
/* Verify the M7 vector table and 1 kHz input tick on PlayEmu. */
#include "hal_board.h"
#include "hal_time_imx.h"
#include "play_hal.h"
#include <stdint.h>

static volatile uint32_t ticks;
void hal_input_tick(void) { ticks++; }

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *info = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = info->id;
    marker[2] = info->app_origin;
    marker[3] = info->ext_ram_base;
    hal_time_imx_init();
    uint32_t rate = hal_time_imx_calibrate_cycles_per_us();
    hal_systick_init();
    uint32_t start = hal_millis();
    while ((uint32_t)(hal_millis() - start) < 12u) { }
    marker[5] = ticks;
    marker[6] = rate;
    marker[4] = rate >= 594u && rate <= 606u && ticks >= 8u &&
                ticks <= 14u ? 0x53595354u : 0u;
    for (;;) { }
}
