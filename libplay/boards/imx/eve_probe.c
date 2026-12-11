/* SPDX-License-Identifier: MIT */
/* Verify the Play RT/Play+ LPSPI3 display bus after LED clock setup. */
#include "hal_board.h"
#include "hal_clock_imx.h"
#include "hal_eve_bus_imx.h"
#include "hal_led_imx.h"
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

    volatile uint32_t *cscmr1 = (volatile uint32_t *)0x400fc01cu;
    volatile uint32_t *pfd528 = (volatile uint32_t *)0x400d8100u;
    *cscmr1 = (*cscmr1 & ~(3u << 29)) | (1u << 29);
    *pfd528 |= 0x800000u;
    if (hal_clock_imx_prepare_semc() != 0u) {
        marker[4] = 0x10u;
        for (;;) { }
    }
    hal_ws2812_init();
    if (hal_led_imx_status() != 0u) {
        marker[4] = 0x20u;
        for (;;) { }
    }
    if (hal_eve_bus_imx_init() != 0u) {
        marker[4] = 0x30u + hal_eve_bus_imx_status();
        for (;;) { }
    }
    hal_eve_bus_imx_power_cycle();
    hal_eve_bus_imx_host_command(0u); /* ACTIVE */
    marker[5] = hal_eve_bus_imx_read8(0x302000u); /* REG_ID */
    if (marker[5] != 0x7cu || hal_eve_bus_imx_status() != 0u) {
        marker[4] = 0x40u;
        for (;;) { }
    }
    hal_eve_bus_imx_write(0x308000u, 0xffffff00u, 4u); /* CMD_DLSTART */
    hal_eve_bus_imx_write(0x308004u, 0x02306090u, 4u); /* CLEAR_COLOR */
    hal_eve_bus_imx_write(0x308008u, 0x26000007u, 4u); /* CLEAR */
    hal_eve_bus_imx_write(0x30800cu, 0u, 4u);          /* DISPLAY */
    hal_eve_bus_imx_write(0x308010u, 0xffffff01u, 4u); /* CMD_SWAP */
    hal_eve_bus_imx_write(0x3020fcu, 20u, 4u);         /* REG_CMD_WRITE */
    marker[4] = hal_eve_bus_imx_status() == 0u ? 0x45564521u : 0x50u;
    for (;;) { }
}
