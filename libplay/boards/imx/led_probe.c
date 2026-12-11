/* SPDX-License-Identifier: MIT */
/* Start one indexed LED transfer on both emulator M7 machines. */
#include "hal_board.h"
#include "hal_clock_imx.h"
#include "hal_led_imx.h"
#include "hal_leds.h"
#include "play_hal.h"

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *info = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = info->id;
    marker[2] = info->app_origin;
    marker[3] = info->ext_ram_base;
    marker[4] = 0u;

    uint32_t old_cbcmr = *(volatile uint32_t *)0x400fc018u;
    hal_ws2812_init();
    if (hal_led_imx_status() != 1u ||
        *(volatile uint32_t *)0x400fc018u != old_cbcmr) {
        marker[4] = 0x08u;
        for (;;) { }
    }

    /* PlayEmu starts without Polyend's loader clock setup. */
    volatile uint32_t *cscmr1 = (volatile uint32_t *)0x400fc01cu;
    volatile uint32_t *pfd528 = (volatile uint32_t *)0x400d8100u;
    *cscmr1 = (*cscmr1 & ~(3u << 29)) | (1u << 29);
    *pfd528 |= 0x800000u;
    if (hal_clock_imx_prepare_semc() != 0u) {
        marker[4] = 0x10u;
        for (;;) { }
    }
    hal_leds_init();
    if (hal_led_imx_status() != 0u) {
        marker[4] = 0x20u + hal_led_imx_status();
        for (;;) { }
    }
    hal_leds_set_index(0, 128u, 64u, 32u);
    hal_leds_show();
    while (hal_ws2812_busy()) { }
    if (hal_led_imx_status() != 0u) {
        marker[4] = 0x30u + hal_led_imx_status();
        for (;;) { }
    }
    hal_leds_clear();
    hal_leds_set_index(159, 20u, 40u, 80u);
    hal_leds_show();
    for (;;) {
        if (hal_led_imx_status() != 0u) marker[4] = 0x30u + hal_led_imx_status();
        else if (!hal_ws2812_busy()) marker[4] = 0x4c454421u; /* LED! */
    }
}
