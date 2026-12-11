/* SPDX-License-Identifier: MIT */
/* Read and program the SGTL5000 through the public platform SDK. */
#include "hal_board.h"
#include "hal_i2c.h"
#include "hal_sgtl5000.h"

static void no_delay(uint32_t ms, void *context)
{
    (void)ms;
    (void)context;
}

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *board = hal_board_info();
    hal_sgtl5000_t codec;
    uint16_t ana = 0u, i2s = 0u, route = 0u;
    marker[0] = 0x4d4f5448u;
    marker[1] = board->id;
    marker[2] = board->app_origin;
    marker[3] = board->ext_ram_base;
    marker[4] = 0u;
    hal_i2c_init();
    /* Probe binaries contain only vector and text sections, so initialize
     * the transport's .data-backed timeout explicitly. */
    hal_i2c_set_timeout_us(500u);
    hal_sgtl5000_bind(&codec, 0u, 0x0au);
    int rc = hal_sgtl5000_prepare_muted(&codec, 32u, no_delay, 0, 0);
    if (rc == 0 && hal_sgtl5000_read(&codec, 0x0024u, &ana) == 0 &&
        hal_sgtl5000_read(&codec, 0x0006u, &i2s) == 0 &&
        hal_sgtl5000_read(&codec, 0x000au, &route) == 0 &&
        codec.chip_id == 0xa011u && ana == 0x0136u &&
        i2s == 0x0130u && route == 0x0070u)
        marker[4] = 0x434f4445u; /* CODE */
    else
        marker[4] = 0xbad00000u | (uint32_t)(-rc & 0xffu);
    marker[5] = codec.chip_id;
    marker[6] = ana;
    marker[7] = i2s;
    marker[8] = route;
    marker[9] = codec.failed_register;
    for (;;) { }
}
