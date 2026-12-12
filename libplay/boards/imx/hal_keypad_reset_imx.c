/* SPDX-License-Identifier: MIT */
/* RT Play / Play+ TCA8418 reset, recovered from stock input setup.
 * Board setup makes GPIO_B1_10 / GPIO2_IO26 an output. Immediately before
 * configuring the two key controllers, both stock firmwares drive it low for
 * 10 ms and high for 10 ms. */
#include "hal_timer.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this driver"
#endif

static volatile uint32_t *reg(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}

static void wait_us(uint32_t us)
{
    uint64_t start = hal_micros();
    while (hal_micros() - start < us) { }
}

void hal_keypad_reset_imx(void)
{
    const uint32_t mask = 1u << 26;
    *reg(0x400fc068u) |= 3u << 30; /* CCM CCGR0 CG15: GPIO2 */
    *reg(0x400fc078u) |= 3u << 2;  /* CCM CCGR4 CG1: IOMUXC */
    *reg(0x401bc088u) = mask;      /* DR_CLEAR before enabling output */
    *reg(0x401f81a4u) = 5u;        /* GPIO_B1_10 / GPIO2_IO26 */
    *reg(0x401bc004u) |= mask;     /* GDIR output */
    wait_us(10000u);
    *reg(0x401bc084u) = mask;      /* DR_SET: release reset */
    wait_us(10000u);
}
