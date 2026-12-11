/* SPDX-License-Identifier: MIT */
/* Exercise SEMC clock startup with a safe FlexSPI source in PlayEmu. */
#include "hal_board.h"
#include "hal_clock_imx.h"
#include <stdint.h>

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *info = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = info->id;
    marker[2] = info->app_origin;
    marker[3] = info->ext_ram_base;

    uint32_t unsafe_status = hal_clock_imx_prepare_semc();
    uint32_t unsafe_pll = *(volatile uint32_t *)0x400d8030u;

    /* The emulator starts at reset, without Polyend's loader clock state.
     * Model a bootloader selecting FlexSPI source 1 and gating PFD2 before
     * allowing the SDK to configure PLL2 and the SEMC root. */
    volatile uint32_t *cscmr1 = (volatile uint32_t *)0x400fc01cu;
    volatile uint32_t *pfd528 = (volatile uint32_t *)0x400d8100u;
    *cscmr1 = (*cscmr1 & ~(3u << 29)) | (1u << 29);
    *pfd528 |= 0x800000u;
    uint32_t status = hal_clock_imx_prepare_semc();
    uint32_t cbcdr = *(volatile uint32_t *)0x400fc014u;
    uint32_t gate = *(volatile uint32_t *)0x400fc074u;
    marker[5] = status;
    marker[6] = cbcdr;
    marker[7] = *pfd528;
    marker[8] = unsafe_status;
    marker[4] = unsafe_status == 5u && unsafe_pll == 0u &&
                status == 0u && (cbcdr & 0x700c0u) == 0x20040u &&
                (gate & 0x30u) == 0x30u &&
                (*pfd528 & 0xff0000u) == ((33u << 16) | 0x400000u)
                ? 0x434c4b21u : 0u;
    for (;;) { }
}
