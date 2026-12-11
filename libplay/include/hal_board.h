/* SPDX-License-Identifier: MIT */
/* Physical Play board identity and image/RAM origins.
 * This describes the target; it does not imply that a driver is available. */
#pragma once
#include <stdint.h>

typedef enum {
    HAL_BOARD_PLAY_K66 = 1,
    HAL_BOARD_PLAY_RT = 2,
    HAL_BOARD_PLAY_PLUS = 3,
} hal_board_id_t;

typedef struct {
    hal_board_id_t id;
    const char *name;
    uint32_t app_origin;
    uint32_t ext_ram_base;
    uint32_t ext_ram_bank_bytes;
    uint8_t ext_ram_banks;
} hal_board_info_t;

/* One of LIBPLAY_BOARD_K66, LIBPLAY_BOARD_RT, LIBPLAY_BOARD_PLUS may be
 * selected at compile time. Legacy K66 builds default to K66. */
const hal_board_info_t *hal_board_info(void);
