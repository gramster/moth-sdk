/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include "hal_board.h"

int main(void)
{
    const hal_board_info_t *b = hal_board_info();
#if defined(LIBPLAY_BOARD_RT)
    assert(b->id == HAL_BOARD_PLAY_RT);
    assert(b->app_origin == HAL_EXPECTED_APP_ORIGIN);
    assert(b->ext_ram_base == 0x80000000u);
    assert(b->ext_ram_banks == 2u);
#elif defined(LIBPLAY_BOARD_PLUS)
    assert(b->id == HAL_BOARD_PLAY_PLUS);
    assert(b->app_origin == HAL_EXPECTED_APP_ORIGIN);
    assert(b->ext_ram_base == 0x80000000u);
    assert(b->ext_ram_banks == 2u);
#else
    assert(b->id == HAL_BOARD_PLAY_K66);
    assert(b->app_origin == 0u);
    assert(b->ext_ram_base == 0x70000000u);
    assert(b->ext_ram_banks == 1u);
#endif
    assert(b->ext_ram_bank_bytes * b->ext_ram_banks == 32u * 1024u * 1024u);
    return 0;
}
