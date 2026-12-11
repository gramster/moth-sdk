/* SPDX-License-Identifier: MIT */
/* PLL2/PFD2 and SEMC root setup, based on the stock-derived Play+ contract. */
#include "hal_clock_imx.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this driver"
#endif

#define CCM 0x400fc000u
#define ANALOG 0x400d8000u
#define CBCDR 0x14u
#define CSCMR1 0x1cu
#define CDHIPR 0x48u
#define CCGR3 0x74u
#define PLL_SYS 0x30u
#define PLL_SYS_SS 0x40u
#define PLL_SYS_NUM 0x50u
#define PLL_SYS_DENOM 0x60u
#define PFD_528 0x100u

static volatile uint32_t *reg(uint32_t base, uint32_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(base + offset);
}

static int pll2_ready(void)
{
    uint32_t pll = *reg(ANALOG, PLL_SYS);
    return (pll & 0x80002001u) == 0x80002001u &&
           (pll & 0x00011000u) == 0u &&
           *reg(ANALOG, PLL_SYS_NUM) == 0u &&
           (*reg(ANALOG, PLL_SYS_SS) & 0x8000u) == 0u;
}

uint32_t hal_clock_imx_prepare_semc(void)
{
    uint32_t flexspi_mux = (*reg(CCM, CSCMR1) >> 29) & 3u;
    if (!pll2_ready()) {
        /* FlexSPI mux 0 shares the SEMC pre-clock; mux 2 uses PFD2.
         * Changing PLL2 in either case could stop instruction fetch. */
        if (flexspi_mux == 0u || flexspi_mux == 2u) return 5u;
        uint32_t pll = *reg(ANALOG, PLL_SYS);
        *reg(ANALOG, PLL_SYS) = (pll & ~0x4000u) | 0x10000u;
        pll = *reg(ANALOG, PLL_SYS);
        *reg(ANALOG, PLL_SYS) = (pll & ~0x1001u) | 0x2001u;
        *reg(ANALOG, PLL_SYS_NUM) = 0u;
        *reg(ANALOG, PLL_SYS_DENOM) = 1u;
        *reg(ANALOG, PLL_SYS_SS) = 0u;
        uint32_t n;
        for (n = 0u; n < 1000000u; n++)
            if (*reg(ANALOG, PLL_SYS) & 0x80000000u) break;
        if (n == 1000000u) return 1u;
        *reg(ANALOG, PLL_SYS) &= ~0x10000u;
        if (!pll2_ready()) return 1u;
    }

    uint32_t pfd = *reg(ANALOG, PFD_528);
    uint32_t fraction = (pfd >> 16) & 0x3fu;
    if (pfd & 0x800000u) {
        if (flexspi_mux == 2u) return 5u;
        uint32_t unchanged = pfd & ~0xff0000u;
        *reg(ANALOG, PFD_528) = unchanged | 0x800000u;
        *reg(ANALOG, PFD_528) = unchanged | (33u << 16);
    } else if (fraction != 33u || (pfd & 0x400000u) == 0u) {
        /* Do not retune an active PFD that another clock root may use. */
        return 1u;
    }
    uint32_t n;
    for (n = 0u; n < 1000000u; n++)
        if (*reg(ANALOG, PFD_528) & 0x400000u) break;
    if (n == 1000000u) return 6u;

    uint32_t mask = 0x700c0u;
    uint32_t target = 0x20040u;
    if ((*reg(CCM, CBCDR) & mask) != target) {
        if (flexspi_mux == 0u) return 5u;
        *reg(CCM, CCGR3) &= ~0x30u;
        *reg(CCM, CBCDR) = (*reg(CCM, CBCDR) & ~mask) | target;
        for (n = 0u; n < 1000000u; n++)
            if ((*reg(CCM, CDHIPR) & 1u) == 0u) break;
        if (n == 1000000u) return 2u;
    }
    *reg(CCM, CCGR3) |= 0x30u;
    return 0u;
}
