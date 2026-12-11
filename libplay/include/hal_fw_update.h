/* SPDX-License-Identifier: MIT */
/* Board-selected firmware update contract. Applications own file discovery,
 * progress UI, and the staging buffer; the SDK owns image validation and
 * installation. Unsupported boards never expose a flash operation. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Current maximum staging requirement. Future board formats may increase
 * this value; callers should use hal_fw_update_stage_bytes() at runtime. */
#define HAL_FW_STAGE_MAX_BYTES 0x000B1000u

typedef enum {
    HAL_FW_OK = 0,
    HAL_FW_ERR_IO,
    HAL_FW_ERR_SYNTAX,
    HAL_FW_ERR_CHECKSUM,
    HAL_FW_ERR_TRUNCATED,
    HAL_FW_ERR_BAD_ADDRESS,
    HAL_FW_ERR_WRONG_DEVICE,
    HAL_FW_ERR_BAD_STACK,
    HAL_FW_ERR_BAD_RESET,
    HAL_FW_ERR_UNSAFE_CONFIG,
    HAL_FW_ERR_BAD_VECTORS,
    HAL_FW_ERR_FLASH,
    HAL_FW_ERR_UNSUPPORTED,
    HAL_FW_ERR_BUFFER
} hal_fw_err_t;

typedef enum {
    HAL_FW_KIND_NONE = 0,
    HAL_FW_KIND_LIBPLAY_CRC,
    HAL_FW_KIND_UNSTAMPED
} hal_fw_kind_t;

typedef struct {
    hal_fw_kind_t kind;
    uint32_t image_bytes;
    uint32_t app_id;       /* valid only for HAL_FW_KIND_LIBPLAY_CRC */
    uint8_t has_companion; /* container also carries another board image */
} hal_fw_image_info_t;

int hal_fw_update_available(void);
size_t hal_fw_update_stage_bytes(void);
const char *hal_fw_update_extension(void); /* without dot; NULL if unavailable */
hal_fw_err_t hal_fw_update_stage_begin(void *buffer, size_t capacity);
hal_fw_err_t hal_fw_update_stage_feed(const uint8_t *data, size_t len);
hal_fw_err_t hal_fw_update_stage_finish(hal_fw_image_info_t *info);
void hal_fw_update_stage_cancel(void);
/* Returns -1 if unavailable or unvalidated. On device, a successful
 * installation resets the board and never returns. SIM_BUILD returns 0. */
int hal_fw_update_install_staged(void);
const char *hal_fw_err_str(hal_fw_err_t err);
