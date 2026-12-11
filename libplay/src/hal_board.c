/* SPDX-License-Identifier: MIT */
#include "hal_board.h"

#if (defined(LIBPLAY_BOARD_K66) + defined(LIBPLAY_BOARD_RT) + \
     defined(LIBPLAY_BOARD_PLUS)) > 1
#error "Select exactly one Play board"
#endif

#if defined(LIBPLAY_BOARD_RT)
static const hal_board_info_t board = {
    HAL_BOARD_PLAY_RT, "Play RT", 0x60020000u, 0x80000000u, 16u * 1024u * 1024u, 2u
};
#elif defined(LIBPLAY_BOARD_PLUS)
static const hal_board_info_t board = {
    HAL_BOARD_PLAY_PLUS, "Play+", 0x60030000u, 0x80000000u, 16u * 1024u * 1024u, 2u
};
#else
static const hal_board_info_t board = {
    HAL_BOARD_PLAY_K66, "Play K66", 0x00000000u, 0x70000000u, 32u * 1024u * 1024u, 1u
};
#endif

const hal_board_info_t *hal_board_info(void)
{
    return &board;
}
