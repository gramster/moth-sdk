/* SPDX-License-Identifier: MIT */
/* Board-selected FT81x byte transport shared by command, font and video
 * writers. The display backend initializes the selected bus first. */
#pragma once
#include <stdint.h>

#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
#include "hal_eve_bus_imx.h"
static inline uint8_t hal_eve_transport_xfer(uint8_t value)
{
    return hal_eve_bus_imx_xfer(value);
}
static inline void hal_eve_transport_cs_low(void)
{
    hal_eve_bus_imx_cs_low();
}
static inline void hal_eve_transport_cs_high(void)
{
    hal_eve_bus_imx_cs_high();
}
#else
#include "play_hal.h"
#include "mk66_regs.h"
static inline uint8_t hal_eve_transport_xfer(uint8_t value)
{
    return hal_spi2_xfer(value);
}
static inline void hal_eve_transport_cs_low(void)
{
    GPIOD->GPIOD_PCOR = 1u << 15;
}
static inline void hal_eve_transport_cs_high(void)
{
    GPIOD->GPIOD_PSOR = 1u << 15;
    for (volatile int i = 0; i < 20; i++) { }
}
#endif
