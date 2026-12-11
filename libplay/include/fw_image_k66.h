/* SPDX-License-Identifier: MIT */
/* MK66 Play PPF image parser and bootloader-contract validator.
 * No SD, UI or flash access; reusable by applications and host tools. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define FW_APP_WINDOW   0x000B1000u
#define FW_SECTOR_SIZE  0x00001000u
#define FW_APP_ID_OFF   0x00000410u
#define FW_FCFG_OFF     0x00000400u
#define FW_RT1062_BASE  0x60000000u
#define FW_RT1062_END   0x61000000u

typedef enum {
    FW_OK = 0,
    FW_ERR_IO,
    FW_ERR_SYNTAX,
    FW_ERR_CHECKSUM,
    FW_ERR_NO_EOF,
    FW_ERR_BAD_ADDR,
    FW_ERR_NO_MK66,
    FW_ERR_BAD_SP,
    FW_ERR_BAD_RESET,
    FW_ERR_BAD_FCFG,
    FW_ERR_BAD_VECT,
    FW_ERR_FLASH,
    FW_ERR_UNSUPPORTED
} fw_err_t;

typedef enum {
    FW_KIND_NONE = 0,
    FW_KIND_LIBPLAY,
    FW_KIND_UNSTAMPED
} fw_kind_t;

typedef struct {
    fw_kind_t kind;
    uint32_t  mk66_bytes;    /* bytes written inside 0x0..0xB0FFF */
    uint32_t  mk66_max_addr; /* highest address + 1 inside 0x0..0xB0FFF */
    uint32_t  sp;
    uint32_t  reset_vec;
    uint32_t  app_id;        /* valid libplay CRC32 when kind == FW_KIND_LIBPLAY */
    uint8_t   has_rt1062;    /* 1 if universal .ppf also carried 0x60000000+ */
} fw_image_info_t;

typedef struct {
    uint8_t  *dst;           /* FW_APP_WINDOW bytes, pre-filled with 0xFF */
    uint32_t  ext_addr;      /* upper address from type 02 / 04 records */
    uint32_t  mk66_bytes;
    uint32_t  mk66_max_addr;
    uint8_t   has_rt1062;
    uint8_t   eof_seen;
    fw_err_t  err;
    char      line[128];
    uint8_t   line_len;
} fw_ppf_parser_t;

/* Pure C streaming Intel HEX parser & MK66 contract validator (host-testable). */
void     fw_ppf_init(fw_ppf_parser_t *p, uint8_t *dst_window);
fw_err_t fw_ppf_feed(fw_ppf_parser_t *p, const uint8_t *buf, size_t len);
fw_err_t fw_ppf_finish(fw_ppf_parser_t *p, fw_image_info_t *out);
const char *fw_err_str(fw_err_t err);
uint32_t fw_crc32_app_id(const uint8_t *window);

