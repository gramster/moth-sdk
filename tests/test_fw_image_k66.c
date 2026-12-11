/* SPDX-License-Identifier: MIT */
#include "fw_image_k66.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t image[FW_APP_WINDOW];
static uint8_t staging[FW_APP_WINDOW];

static fw_err_t record(fw_ppf_parser_t *parser, uint8_t type, uint16_t address,
                       const uint8_t *data, uint8_t count)
{
    char line[80];
    unsigned sum = count + (address >> 8) + (address & 0xffu) + type;
    int n = snprintf(line, sizeof line, ":%02X%04X%02X", count, address, type);
    for (uint8_t i = 0; i < count; ++i) {
        sum += data[i];
        n += snprintf(line + n, sizeof line - (size_t)n, "%02X", data[i]);
    }
    n += snprintf(line + n, sizeof line - (size_t)n, "%02X\n",
                  (unsigned)(-sum) & 0xffu);
    return fw_ppf_feed(parser, (const uint8_t *)line, (size_t)n);
}

static fw_err_t valid_image(fw_ppf_parser_t *parser, int stamped,
                            fw_image_info_t *info)
{
    memset(image, 0xff, sizeof image);
    image[0] = 0x00; image[1] = 0x00; image[2] = 0x03; image[3] = 0x20;
    image[4] = 0xd1; image[5] = 0x01; image[6] = 0x00; image[7] = 0x00;
    image[0x40c] = 0xde; image[0x40d] = 0xf9;
    if (stamped) {
        uint32_t crc = fw_crc32_app_id(image);
        for (unsigned i = 0; i < 4; ++i)
            image[FW_APP_ID_OFF + i] = (uint8_t)(crc >> (8u * i));
    }
    fw_ppf_init(parser, staging);
    for (uint16_t off = 0; off < 0x420u; off += 16u) {
        fw_err_t err = record(parser, 0, off, image + off, 16);
        if (err != FW_OK) return err;
    }
    if (record(parser, 1, 0, NULL, 0) != FW_OK) return parser->err;
    return fw_ppf_finish(parser, info);
}

int main(void)
{
    fw_ppf_parser_t parser;
    fw_image_info_t info;
    if (valid_image(&parser, 1, &info) != FW_OK ||
        info.kind != FW_KIND_LIBPLAY || info.app_id == 0u ||
        info.sp != 0x20030000u || info.reset_vec != 0x1d1u) return 1;
    if (valid_image(&parser, 0, &info) != FW_OK ||
        info.kind != FW_KIND_UNSTAMPED) return 2;
    staging[FW_FCFG_OFF + 12u] = 0xfe;
    if (fw_ppf_finish(&parser, &info) != FW_ERR_BAD_FCFG) return 3;
    fw_ppf_init(&parser, staging);
    const uint8_t upper[] = { 0xff, 0xff };
    const uint8_t payload[] = { 1, 2, 3, 4 };
    if (record(&parser, 4, 0, upper, 2) != FW_OK ||
        record(&parser, 0, 0xfffeu, payload, 4) != FW_ERR_BAD_ADDR) return 4;
    puts("fw-image-k66-test: validated image IDs and flash config, rejected high address");
    return 0;
}
