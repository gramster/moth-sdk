/* SPDX-License-Identifier: MIT */
/* Early memory hook required by startup_app.S. */
#include "hal_semc_imx.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this hook"
#endif

int board_memory_init(void)
{
    return (int)hal_semc_imx_init();
}
