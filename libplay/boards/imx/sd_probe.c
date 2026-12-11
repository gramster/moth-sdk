/* SPDX-License-Identifier: MIT */
/* Public SD block API over USDHC1 on Play RT and Play+. */
#include "hal_board.h"
#include "hal_clock_imx.h"
#include "hal_time_imx.h"
#include "play_hal.h"

static uint8_t block[512];

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *board = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = board->id;
    marker[2] = board->app_origin;
    marker[3] = board->ext_ram_base;
    marker[4] = 0u;
    hal_time_imx_init();
    volatile uint32_t *cscmr1 = (volatile uint32_t *)0x400fc01cu;
    volatile uint32_t *pfd528 = (volatile uint32_t *)0x400d8100u;
    *cscmr1 = (*cscmr1 & ~(3u << 29)) | (1u << 29);
    *pfd528 |= 0x800000u;
    if (hal_clock_imx_prepare_semc() != 0u) { marker[4] = 0x10u; for (;;) { } }
    if (hal_sd_init() != 0 || !hal_sd_ready()) {
        marker[4] = 0x20u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        for (;;) { }
    }
    if (hal_sd_read_block(0u, block) != 0 ||
        block[510] != 0x55u || block[511] != 0xaau) {
        marker[4] = 0x30u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        marker[7] = ((uint32_t)block[510] << 8) | block[511];
        marker[8] = hal_sd_last_fail.sub;
        for (;;) { }
    }
    if (hal_sd_set_clock(1) != 0) { marker[4] = 0x40u; for (;;) { } }
    for (unsigned i = 0; i < sizeof block; i++) block[i] = (uint8_t)(i ^ 0x5au);
    if (hal_sd_write_block(100000u, block) != 0) {
        marker[4] = 0x50u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        for (;;) { }
    }
    for (unsigned i = 0; i < sizeof block; i++) block[i] = 0u;
    if (hal_sd_read_block(100000u, block) != 0) {
        marker[4] = 0x60u;
        for (;;) { }
    }
    for (unsigned i = 0; i < sizeof block; i++)
        if (block[i] != (uint8_t)(i ^ 0x5au)) {
            marker[4] = 0x70u;
            for (;;) { }
        }
    if (hal_sd_sync() != 0 || hal_sd_writes != 1u || hal_sd_reads != 2u) {
        marker[4] = 0x80u;
        for (;;) { }
    }
    marker[4] = 0x53442121u; /* SD!! */
    for (;;) { }
}
