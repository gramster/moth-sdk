/* SPDX-License-Identifier: MIT */
#include "hal_fw_update.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#include "fw_image_k66.h"
#if defined(__arm__) && !defined(SIM_BUILD)
#include "hal_flash_k66.h"
#include "play_hal.h"
_Static_assert(FW_APP_WINDOW == HAL_FLASH_APP_WINDOW, "K66 flash window mismatch");
_Static_assert(FW_SECTOR_SIZE == HAL_FLASH_SECTOR_SIZE, "K66 flash sector mismatch");
#endif
_Static_assert(FW_APP_WINDOW == HAL_FW_STAGE_MAX_BYTES, "stage capacity mismatch");

static fw_ppf_parser_t s_parser;
static uint8_t s_started;
static uint8_t s_validated;

static hal_fw_err_t from_k66(fw_err_t err)
{
    switch (err) {
    case FW_OK: return HAL_FW_OK;
    case FW_ERR_IO: return HAL_FW_ERR_IO;
    case FW_ERR_SYNTAX: return HAL_FW_ERR_SYNTAX;
    case FW_ERR_CHECKSUM: return HAL_FW_ERR_CHECKSUM;
    case FW_ERR_NO_EOF: return HAL_FW_ERR_TRUNCATED;
    case FW_ERR_BAD_ADDR: return HAL_FW_ERR_BAD_ADDRESS;
    case FW_ERR_NO_MK66: return HAL_FW_ERR_WRONG_DEVICE;
    case FW_ERR_BAD_SP: return HAL_FW_ERR_BAD_STACK;
    case FW_ERR_BAD_RESET: return HAL_FW_ERR_BAD_RESET;
    case FW_ERR_BAD_FCFG: return HAL_FW_ERR_UNSAFE_CONFIG;
    case FW_ERR_BAD_VECT: return HAL_FW_ERR_BAD_VECTORS;
    case FW_ERR_FLASH: return HAL_FW_ERR_FLASH;
    case FW_ERR_UNSUPPORTED: return HAL_FW_ERR_UNSUPPORTED;
    default: return HAL_FW_ERR_SYNTAX;
    }
}
#endif

int hal_fw_update_available(void)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    return 0;
#else
    return 1;
#endif
}

size_t hal_fw_update_stage_bytes(void)
{
    return hal_fw_update_available() ? HAL_FW_STAGE_MAX_BYTES : 0u;
}

const char *hal_fw_update_extension(void)
{
    return hal_fw_update_available() ? "PPF" : NULL;
}

hal_fw_err_t hal_fw_update_stage_begin(void *buffer, size_t capacity)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    (void)buffer;
    (void)capacity;
    return HAL_FW_ERR_UNSUPPORTED;
#else
    s_started = s_validated = 0u;
    if (!buffer || capacity < FW_APP_WINDOW ||
        ((uintptr_t)buffer & 3u) != 0u)
        return HAL_FW_ERR_BUFFER;
    fw_ppf_init(&s_parser, buffer);
    s_started = 1u;
    return HAL_FW_OK;
#endif
}

hal_fw_err_t hal_fw_update_stage_feed(const uint8_t *data, size_t len)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    (void)data;
    (void)len;
    return HAL_FW_ERR_UNSUPPORTED;
#else
    if (!s_started || s_validated || (!data && len)) return HAL_FW_ERR_BUFFER;
    return from_k66(fw_ppf_feed(&s_parser, data, len));
#endif
}

hal_fw_err_t hal_fw_update_stage_finish(hal_fw_image_info_t *info)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    (void)info;
    return HAL_FW_ERR_UNSUPPORTED;
#else
    fw_image_info_t k66;
    fw_err_t err;
    if (!s_started || !info) return HAL_FW_ERR_BUFFER;
    s_validated = 0u;
    err = fw_ppf_finish(&s_parser, &k66);
    if (err != FW_OK) return from_k66(err);
    info->kind = k66.kind == FW_KIND_LIBPLAY
                     ? HAL_FW_KIND_LIBPLAY_CRC : HAL_FW_KIND_UNSTAMPED;
    info->image_bytes = k66.mk66_bytes;
    info->app_id = k66.app_id;
    info->has_companion = k66.has_rt1062;
    s_validated = 1u;
    return HAL_FW_OK;
#endif
}

void hal_fw_update_stage_cancel(void)
{
#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
    s_started = s_validated = 0u;
#endif
}

int hal_fw_update_install_staged(void)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    return -1;
#else
    fw_image_info_t info;
    if (!s_started || !s_validated ||
        fw_ppf_finish(&s_parser, &info) != FW_OK) return -1;
#if defined(__arm__) && !defined(SIM_BUILD)
    hal_audio_output_mute(1);
    hal_audio_amp(0);
    hal_flash_k66_replace_and_reboot((const uint32_t *)s_parser.dst);
#else
    return 0;
#endif
#endif
}

const char *hal_fw_err_str(hal_fw_err_t err)
{
    switch (err) {
    case HAL_FW_OK: return "OK";
    case HAL_FW_ERR_IO: return "SD READ ERROR";
    case HAL_FW_ERR_SYNTAX: return "INVALID IMAGE HEX";
    case HAL_FW_ERR_CHECKSUM: return "HEX CHECKSUM ERR";
    case HAL_FW_ERR_TRUNCATED: return "TRUNCATED IMAGE";
    case HAL_FW_ERR_BAD_ADDRESS: return "OUTSIDE APP WINDOW";
    case HAL_FW_ERR_WRONG_DEVICE: return "WRONG DEVICE IMAGE";
    case HAL_FW_ERR_BAD_STACK: return "BAD STACK PTR";
    case HAL_FW_ERR_BAD_RESET: return "BAD RESET VECTOR";
    case HAL_FW_ERR_UNSAFE_CONFIG: return "BAD FLASH CONFIG";
    case HAL_FW_ERR_BAD_VECTORS: return "EMPTY VECTOR TABLE";
    case HAL_FW_ERR_FLASH: return "FLASH WRITE ERR";
    case HAL_FW_ERR_UNSUPPORTED: return "UPDATER UNAVAILABLE";
    case HAL_FW_ERR_BUFFER: return "STAGING BUFFER ERR";
    default: return "UNKNOWN ERROR";
    }
}
