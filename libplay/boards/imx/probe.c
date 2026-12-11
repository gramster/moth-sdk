/* SPDX-License-Identifier: MIT */
/* A boot-only marker for PlayEmu. No RT/Play+ peripheral driver is implied. */
#include "hal_board.h"
#include <stdint.h>

int main(void)
{
    const hal_board_info_t *info = hal_board_info();
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    marker[0] = 0x4D4F5448u; /* MOTH */
    marker[1] = (uint32_t)info->id;
    marker[2] = info->app_origin;
    marker[3] = info->ext_ram_base;
    for (;;) { }
}
