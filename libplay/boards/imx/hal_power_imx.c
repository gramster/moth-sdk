/* SPDX-License-Identifier: MIT */
/* Play RT/Play+ power latch. Both stock images configure GPIO1_IO22 and
 * GPIO1_IO27 as low outputs; Tracker CE calls the related pins POWER_SET
 * and POWER_RESET, and raises RESET after the button has been released. */
#include "play_hal.h"
#include "hal_power_imx.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for the i.MX power backend"
#endif

#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
#define GPIO1_BASE 0x401b8000u
#define POWER_BUTTON (1u << 20)
#define POWER_SET    (1u << 22)
#define POWER_RESET  (1u << 27)
static volatile uint32_t *reg(uint32_t address)
{ return (volatile uint32_t *)(uintptr_t)address; }
#endif

void hal_power_init_imx(void)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    /* CCM CCGR1 CG13, GPIO1. Preload both levels low before enabling
     * output, so startup cannot pulse the power-switch reset input. */
    *reg(0x400fc06cu) |= 3u << 26;
    *reg(GPIO1_BASE + 0x88u) = POWER_SET | POWER_RESET; /* DR_CLEAR */
    *reg(GPIO1_BASE + 0x04u) |= POWER_SET | POWER_RESET; /* GDIR */
    *reg(0x401f8114u) = 5u; /* GPIO_AD_B1_06 -> GPIO1_IO22 */
    *reg(0x401f8128u) = 5u; /* GPIO_AD_B1_11 -> GPIO1_IO27 */
#endif
}

int hal_power_button_id(void)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    return (int)HAL_BUTTON_POWER_ID;
#else
    return -1;
#endif
}

int hal_power_off(void)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    if ((*reg(GPIO1_BASE + 0x08u) & POWER_BUTTON) != 0u) return -2;
    /* Tracker CE PowerControl::turnPowerOff(): RESET high, SET low. */
    *reg(GPIO1_BASE + 0x84u) = POWER_RESET; /* DR_SET */
    *reg(GPIO1_BASE + 0x88u) = POWER_SET;   /* DR_CLEAR */
    return 0;
#else
    return -1;
#endif
}
