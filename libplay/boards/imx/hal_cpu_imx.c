/* SPDX-License-Identifier: MIT */
/* RT1062 core rate measured by the HAL during startup. */
#include "hal_cpu.h"
#include "hal_time_imx.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select a Play M7 board"
#endif

uint32_t hal_cpu_cycles_per_us(void)
{
    return hal_time_imx_cycles_per_us();
}
