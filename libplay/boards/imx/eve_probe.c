/* SPDX-License-Identifier: MIT */
/* Verify the Play RT/Play+ LPSPI3 display bus after LED clock setup. */
#include "hal_board.h"
#include "hal_clock_imx.h"
#include "hal_eve_bus_imx.h"
#include "hal_display_upload_check.h"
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
    hal_display_init();
    marker[5] = hal_eve_read_reg(0x302000u); /* REG_ID via public API */
    marker[6] = hal_eve_read_reg(0x302070u); /* configured PCLK */
    if (!hal_display_check() || marker[5] != 0x7cu || marker[6] != 9u) {
        marker[4] = 0x40u;
        for (;;) { }
    }
    hal_eve_bus_imx_write(0x000100u, 0x5a31c7e2u, 4u);
    uint32_t readback = 0u;
    uint32_t crc = 0u;
    if (hal_display_read_ramg(0x100u, &readback, 4u) != 0 ||
        readback != 0x5a31c7e2u ||
        hal_display_crc_ramg_ex(0x100u, 4u, &crc) != 0 ||
        crc != hal_upload_crc32(&readback, 4u)) {
        marker[4] = 0x41u;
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
