/* SPDX-License-Identifier: MIT */
#include "fw_image_k66.h"
#include <string.h>

/* Expected MK66 FTFE Flash Configuration Field at 0x400..0x40F.
 * Byte 0x40C = 0xDE (FSEC: unsecured, mass-erase enabled), 0x40D = 0xF9 (FOPT).
 * Refusing any other value guarantees the chip can never be locked. */
static const uint8_t s_fcfg_expected[16] = {
    0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
    0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xDEu, 0xF9u, 0xFFu, 0xFFu
};

static uint32_t rd32_le(const uint8_t *p, uint32_t off)
{
    return (uint32_t)p[off]
         | ((uint32_t)p[off + 1u] << 8)
         | ((uint32_t)p[off + 2u] << 16)
         | ((uint32_t)p[off + 3u] << 24);
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int hex_byte(const char *s)
{
    int hi = hex_nibble(s[0]);
    int lo = hex_nibble(s[1]);
    if (hi < 0 || lo < 0) return -1;
    return (hi << 4) | lo;
}

uint32_t fw_crc32_app_id(const uint8_t *window)
{
    uint32_t crc = 0xFFFFFFFFu;
    uint32_t i;

    for (i = 0u; i < FW_APP_WINDOW; i++) {
        uint8_t b = (i >= FW_APP_ID_OFF && i < FW_APP_ID_OFF + 4u)
                        ? 0u : window[i];
        int bit;
        crc ^= (uint32_t)b;
        for (bit = 0; bit < 8; bit++) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

const char *fw_err_str(fw_err_t err)
{
    switch (err) {
    case FW_OK:            return "OK";
    case FW_ERR_IO:        return "SD READ ERROR";
    case FW_ERR_SYNTAX:    return "INVALID PPF HEX";
    case FW_ERR_CHECKSUM:  return "HEX CHECKSUM ERR";
    case FW_ERR_NO_EOF:    return "TRUNCATED PPF";
    case FW_ERR_BAD_ADDR:  return "OUTSIDE APP WINDOW";
    case FW_ERR_NO_MK66:   return "NOT MK66 FIRMWARE";
    case FW_ERR_BAD_SP:    return "BAD STACK PTR";
    case FW_ERR_BAD_RESET: return "BAD RESET VECTOR";
    case FW_ERR_BAD_FCFG:  return "BAD FLASH CONFIG";
    case FW_ERR_BAD_VECT:  return "EMPTY VECTOR TABLE";
    case FW_ERR_FLASH:     return "FLASH WRITE ERR";
    case FW_ERR_UNSUPPORTED: return "UPDATER UNAVAILABLE";
    default:               return "UNKNOWN ERROR";
    }
}

void fw_ppf_init(fw_ppf_parser_t *p, uint8_t *dst_window)
{
    memset(p, 0, sizeof *p);
    p->dst = dst_window;
    memset(dst_window, 0xFF, FW_APP_WINDOW);
}

static fw_err_t parse_line(fw_ppf_parser_t *p)
{
    uint32_t len = p->line_len;
    uint8_t raw[40];
    uint8_t count, rectype;
    uint16_t addr16;
    uint32_t sum = 0u;
    uint32_t i, nbytes;

    /* Trim trailing whitespace. */
    while (len > 0u && (p->line[len - 1u] == ' ' || p->line[len - 1u] == '\t'))
        len--;
    if (len == 0u) return FW_OK;
    if (p->line[0] != ':') return FW_ERR_SYNTAX;
    if (len < 11u || ((len - 1u) & 1u) != 0u) return FW_ERR_SYNTAX;

    nbytes = (len - 1u) / 2u;
    if (nbytes > sizeof raw) return FW_ERR_SYNTAX;

    for (i = 0u; i < nbytes; i++) {
        int b = hex_byte(&p->line[1u + i * 2u]);
        if (b < 0) return FW_ERR_SYNTAX;
        raw[i] = (uint8_t)b;
        sum += (uint32_t)b;
    }

    count = raw[0];
    if (nbytes != (uint32_t)count + 5u) return FW_ERR_SYNTAX;
    if ((sum & 0xFFu) != 0u) return FW_ERR_CHECKSUM;

    addr16 = (uint16_t)(((uint16_t)raw[1] << 8) | raw[2]);
    rectype = raw[3];

    switch (rectype) {
    case 0x00u: {
        const uint8_t *data = &raw[4];
        p->eof_seen = 0u;
        for (i = 0u; i < count; i++) {
            uint64_t a = (uint64_t)p->ext_addr + (uint32_t)addr16 + i;
            if (a < FW_APP_WINDOW) {
                p->dst[a] = data[i];
                p->mk66_bytes++;
                if (a + 1u > p->mk66_max_addr)
                    p->mk66_max_addr = (uint32_t)(a + 1u);
            } else if (a >= FW_RT1062_BASE && a < FW_RT1062_END) {
                /* Universal official Polyend .ppf also carries the i.MX RT1062
                 * (Play Rev 2 / Play+) FlexSPI image at 0x60020000+.  Its HEX
                 * checksum was verified above; ignore payload on MK66. */
                p->has_rt1062 = 1u;
            } else {
                /* Refuse anything outside the 0x0..0xB0FFF MK66 app window
                 * (including bootloader / upper MK66 flash). */
                return FW_ERR_BAD_ADDR;
            }
        }
        return FW_OK;
    }
    case 0x01u:
        if (count != 0u) return FW_ERR_SYNTAX;
        p->eof_seen = 1u;
        p->ext_addr = 0u;
        return FW_OK;
    case 0x02u:
        if (count != 2u) return FW_ERR_SYNTAX;
        p->eof_seen = 0u;
        p->ext_addr = (((uint32_t)raw[4] << 8) | raw[5]) << 4;
        return FW_OK;
    case 0x04u:
        if (count != 2u) return FW_ERR_SYNTAX;
        p->eof_seen = 0u;
        p->ext_addr = (((uint32_t)raw[4] << 8) | raw[5]) << 16;
        return FW_OK;
    case 0x05u:
        if (count != 4u) return FW_ERR_SYNTAX;
        return FW_OK;
    default:
        return FW_ERR_SYNTAX;
    }
}

fw_err_t fw_ppf_feed(fw_ppf_parser_t *p, const uint8_t *buf, size_t len)
{
    size_t i;

    if (p->err != FW_OK) return p->err;
    for (i = 0; i < len; i++) {
        char c = (char)buf[i];
        if (c == '\r' || c == '\n') {
            if (p->line_len > 0u) {
                p->err = parse_line(p);
                p->line_len = 0u;
                if (p->err != FW_OK) return p->err;
            }
        } else {
            if (p->line_len >= sizeof(p->line) - 1u) {
                p->err = FW_ERR_SYNTAX;
                return p->err;
            }
            p->line[p->line_len++] = c;
        }
    }
    return FW_OK;
}

fw_err_t fw_ppf_finish(fw_ppf_parser_t *p, fw_image_info_t *out)
{
    uint32_t sp, rv, target, stored_id, crc;
    int sp_ok, vec_nonzero = 0;
    uint32_t i;

    if (p->err != FW_OK) return p->err;
    if (p->line_len > 0u) {
        p->err = parse_line(p);
        p->line_len = 0u;
        if (p->err != FW_OK) return p->err;
    }
    if (!p->eof_seen) {
        p->err = FW_ERR_NO_EOF;
        return p->err;
    }
    if (p->mk66_bytes < 0x414u) {
        p->err = FW_ERR_NO_MK66;
        return p->err;
    }

    sp = rd32_le(p->dst, 0u);
    rv = rd32_le(p->dst, 4u);

    sp_ok = ((sp >= 0x1FFF0000u && sp <= 0x1FFFFFFFu) ||
             (sp >= 0x20000000u && sp <= 0x20030000u)) &&
            ((sp & 7u) == 0u);
    if (!sp_ok) {
        p->err = FW_ERR_BAD_SP;
        return p->err;
    }

    target = rv & ~1u;
    if ((rv & 1u) == 0u || target < 0x1D0u || target >= FW_APP_WINDOW) {
        p->err = FW_ERR_BAD_RESET;
        return p->err;
    }

    for (i = 0u; i < 0x20u; i++) {
        if (p->dst[i] != 0u && p->dst[i] != 0xFFu) {
            vec_nonzero = 1;
            break;
        }
    }
    if (!vec_nonzero) {
        p->err = FW_ERR_BAD_VECT;
        return p->err;
    }

    if (memcmp(&p->dst[FW_FCFG_OFF], s_fcfg_expected, 16u) != 0) {
        p->err = FW_ERR_BAD_FCFG;
        return p->err;
    }

    stored_id = rd32_le(p->dst, FW_APP_ID_OFF);
    crc = fw_crc32_app_id(p->dst);

    if (out) {
        memset(out, 0, sizeof *out);
        out->mk66_bytes = p->mk66_bytes;
        out->mk66_max_addr = p->mk66_max_addr;
        out->sp = sp;
        out->reset_vec = rv;
        out->has_rt1062 = p->has_rt1062;
        if (stored_id != 0u && stored_id != 0xFFFFFFFFu && stored_id == crc) {
            out->kind = FW_KIND_LIBPLAY;
            out->app_id = stored_id;
        } else {
            out->kind = FW_KIND_UNSTAMPED;
            out->app_id = 0u;
        }
    }
    return FW_OK;
}

