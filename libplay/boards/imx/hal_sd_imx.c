/* SPDX-License-Identifier: MIT */
/* Play RT/Play+ USDHC1 PIO block I/O. Clock and pin choices follow the stock
 * Play+ trace and the shared RT display/SD board analysis. */
#include "play_hal.h"
#include "hal_timer.h"
#include "hal_debug.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for this SD backend"
#endif

#define CCM 0x400fc000u
#define ANALOG 0x400d8000u
#define GPIO3 0x401c0000u
#define USDHC 0x402c0000u
#define PRS_CIHB 1u
#define PRS_CDIHB 2u
#define PRS_SDSTB 8u
#define PRS_BWEN 0x400u
#define PRS_BREN 0x800u
#define IRQ_CC 1u
#define IRQ_TC 2u
#define IRQ_BWR 0x10u
#define IRQ_BRR 0x20u
#define IRQ_CMD_ERR 0x000f0000u
#define IRQ_DATA_ERR 0x10700000u
#define R1_ERROR_MASK 0xfdf9e000u
#define MIX_DTDSEL 0x10u
#define MIX_BCEN 0x02u
#define MIX_AC12EN 0x04u
#define MIX_MSBSEL 0x20u
#define XF_DPSEL 0x200000u
#define XF_CCCEN 0x80000u
#define XF_CICEN 0x100000u

volatile uint32_t hal_debug_sd[16];
volatile uint32_t hal_sd_dbg[16];
volatile uint32_t hal_sd_multi_use_acmd23 = 1u;
volatile uint32_t hal_sd_multi_use_ac12 = 1u;
volatile hal_sd_fail_t hal_sd_last_fail;
volatile uint32_t hal_sd_wbusy_last_us, hal_sd_wbusy_max_us, hal_sd_wbusy_over250;
volatile uint32_t hal_sd_rbusy_last_us, hal_sd_rbusy_max_us, hal_sd_rbusy_over100;
volatile uint32_t hal_sd_wbusy_hist[8];
volatile uint32_t hal_sd_writes, hal_sd_reads;
volatile uint32_t hal_sd_init_cmd0, hal_sd_init_r7, hal_sd_init_cmd55;
volatile uint32_t hal_sd_init_ocr, hal_sd_init_rca, hal_sd_init_irq;
volatile uint32_t hal_sd_init_sub, hal_sd_init_rc;

static uint32_t card_rca, high_capacity, card_ready;
static uint64_t sector_count;
static uint32_t sd_clock_hz = 140625u;
static hal_sd_block_t *active_write;
static hal_sd_multi_t *active_multi;

static volatile uint32_t *reg(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}

static int wait_bits(uint32_t address, uint32_t mask, int set,
                     uint32_t timeout_us)
{
    uint32_t start = (uint32_t)hal_micros();
    do {
        if (((*reg(address) & mask) != 0u) == !!set) return 0;
    } while ((uint32_t)hal_micros() - start < timeout_us);
    hal_sd_last_fail.irqstat = *reg(USDHC + 0x30u);
    hal_sd_last_fail.prsstat = *reg(USDHC + 0x24u);
    hal_sd_last_fail.micros = (uint32_t)hal_micros() - start;
    return -1;
}

static uint32_t command(unsigned index, uint32_t argument,
                        unsigned response_type, uint32_t extra)
{
    if (wait_bits(USDHC + 0x24u, PRS_CIHB, 0, 100000u) != 0) return 0xffffffffu;
    *reg(USDHC + 0x30u) = 0xffffffffu;
    *reg(USDHC + 0x48u) &= ~0xb7u; /* no DMA/multi/auto CMD */
    uint32_t flags = (uint32_t)index << 24;
    if (response_type) {
        flags |= (response_type == 2u ? 1u :
                  response_type == 4u ? 3u : 2u) << 16;
        /* R2 is a 136-bit CID/CSD response with CRC but no command-index
         * field. Enabling CICEN makes real USDHC report CIE on CMD2/CMD9;
         * the QEMU SDHCI model does not currently reject this. NXP's USDHC
         * driver also uses CCCEN without CICEN for R2. */
        if (response_type != 3u) flags |= XF_CCCEN;
        if (response_type != 2u && response_type != 3u)
            flags |= XF_CICEN;
    }
    *reg(USDHC + 0x08u) = argument;
    *reg(USDHC + 0x0cu) = flags | extra;
    uint32_t start = (uint32_t)hal_micros();
    do {
        uint32_t status = *reg(USDHC + 0x30u);
        if (status & IRQ_CMD_ERR) { hal_sd_last_fail.code = status; return 0xffffffffu; }
        if (status & IRQ_CC) {
            *reg(USDHC + 0x30u) = IRQ_CC;
            return response_type ? *reg(USDHC + 0x10u) : 0u;
        }
    } while ((uint32_t)hal_micros() - start < 100000u);
    hal_sd_last_fail.code = 0xdead0000u | index;
    return 0xffffffffu;
}

static uint64_t csd_sectors(const uint32_t csd[4])
{
    unsigned structure = csd[3] >> 30;
    if (structure == 1u) {
        uint32_t size = ((csd[2] & 0x3fu) << 16) | (csd[1] >> 16);
        return ((uint64_t)size + 1u) * 1024u;
    }
    if (structure == 0u) {
        unsigned read_len = (csd[2] >> 16) & 0xfu;
        if (read_len < 9u || read_len > 11u) return 0u;
        uint32_t size = ((csd[2] & 0x3ffu) << 2) | (csd[1] >> 30);
        unsigned mult = (csd[1] >> 15) & 7u;
        return ((uint64_t)size + 1u) << (mult + 2u + read_len - 9u);
    }
    return 0u;
}

int hal_sd_ready(void)
{
    hal_sd_dbg[4] = *reg(GPIO3 + 0x08u); /* current card-detect level */
    if ((hal_sd_dbg[4] & (1u << 2)) != 0u) card_ready = 0u;
    return card_ready != 0u;
}

int hal_sd_set_clock(int fast)
{
    if (!card_ready) return -1;
    /* PFD2 288 MHz / 4 USDHC root = 72 MHz. CLKFS2 / DVS3 = 6 MHz. */
    uint32_t sys = *reg(USDHC + 0x2cu);
    sys &= ~0x0fff0u;
    sys |= (fast ? (2u << 8) | (2u << 4) : (16u << 8) | (15u << 4));
    sys |= 14u << 16;
    *reg(USDHC + 0x2cu) = sys;
    if (wait_bits(USDHC + 0x24u, PRS_SDSTB, 1, 100000u) != 0) return -1;
    sd_clock_hz = fast ? 6000000u : 140625u;
    return 0;
}

static int sd_init_fail(void)
{
    hal_sd_init_rc = UINT32_MAX;
    hal_sd_last_fail.sub = hal_sd_init_sub;
    hal_sd_last_fail.irqstat = *reg(USDHC + 0x30u);
    hal_sd_last_fail.prsstat = *reg(USDHC + 0x24u);
    return -1;
}

int hal_sd_init(void)
{
    card_ready = 0u;
    active_write = 0;
    active_multi = 0;
    hal_sd_init_rc = UINT32_MAX;
    hal_sd_init_sub = 1u;
    hal_sd_last_fail.code = 0u;
    /* This driver polls USDHC1. The bootloader can leave a card-insertion
     * interrupt armed; disable and clear it before the absent-card early
     * return, otherwise hot insertion can jump into the default handler. */
    *reg(0xe000e18cu) = 1u << 14; /* NVIC ICER3, USDHC1 IRQ 110 */
    *reg(0xe000e28cu) = 1u << 14; /* NVIC ICPR3 */
    *reg(CCM + 0x7cu) |= 3u << 2; /* USDHC1 gate for register access */
    *reg(USDHC + 0x38u) = 0u;     /* IRQ_SIGNAL_ENABLE */
    *reg(USDHC + 0x30u) = 0xffffffffu; /* clear pending card events */
    *reg(CCM + 0x70u) |= 3u << 26; /* GPIO3 gate */
    *reg(0x401f81dcu) = 5u; /* SD_B1_02 card detect, active low */
    *reg(0x401f83ccu) = 0x70b0u;
    *reg(GPIO3 + 0x04u) &= ~(1u << 2);
    /* Card detect is polled. The stock image may leave its GPIO3 edge
     * interrupt armed even when USDHC1 IRQ is disabled. */
    *reg(GPIO3 + 0x14u) &= ~(1u << 2); /* GPIO3 IMR */
    *reg(GPIO3 + 0x18u) = 1u << 2;    /* GPIO3 ISR, write-one-clear */
    *reg(0xe000e288u) = 1u << 20;   /* NVIC ICPR2, GPIO3 IRQ 84 */
    hal_sd_dbg[2] = *reg(GPIO3 + 0x08u); /* physical card-detect level */
    hal_sd_dbg[3] = *reg(GPIO3 + 0x04u); /* direction */
    if ((hal_sd_dbg[2] & (1u << 2)) != 0u) return sd_init_fail();
    hal_sd_init_sub = 2u;
    uint32_t pll = *reg(ANALOG + 0x30u);
    uint32_t pfd = *reg(ANALOG + 0x100u);
    hal_sd_dbg[0] = pll;
    hal_sd_dbg[1] = pfd;
    if ((pll & 0x80002001u) != 0x80002001u ||
        (pfd & 0x00ff0000u) != ((33u << 16) | 0x00400000u)) return sd_init_fail();
    hal_sd_init_sub = 3u;
    *reg(CCM + 0x7cu) &= ~(3u << 2); /* close USDHC1 gate */
    *reg(CCM + 0x1cu) &= ~(1u << 16); /* PFD2 source */
    *reg(CCM + 0x24u) = (*reg(CCM + 0x24u) & ~0x3800u) | (3u << 11);
    *reg(CCM + 0x7cu) |= 3u << 2;
    for (unsigned pin = 0u; pin < 6u; pin++) {
        *reg(0x401f81bcu + 4u * pin) = 0u;
        *reg(0x401f83acu + 4u * pin) = pin == 1u ? 0x0110f1u : 0x01f0f1u;
    }
    hal_sd_init_sub = 4u;
    *reg(USDHC + 0x2cu) |= 0x07000000u; /* reset all/command/data */
    if (wait_bits(USDHC + 0x2cu, 0x07000000u, 0, 100000u) != 0) return sd_init_fail();
    *reg(USDHC + 0x28u) = (*reg(USDHC + 0x28u) & ~0x33eu) | 0x20u;
    *reg(USDHC + 0x48u) &= ~1u;
    *reg(USDHC + 0x38u) = 0u;
    *reg(USDHC + 0x34u) = 0xffffffffu;
    *reg(USDHC + 0x30u) = 0xffffffffu;
    *reg(USDHC + 0x2cu) = (*reg(USDHC + 0x2cu) & ~0xffff0u) |
                            (16u << 8) | (15u << 4) | (14u << 16);
    hal_sd_init_sub = 5u;
    if (wait_bits(USDHC + 0x24u, PRS_SDSTB, 1, 100000u) != 0) return sd_init_fail();
    hal_sd_init_sub = 6u;
    *reg(USDHC + 0x2cu) |= 1u << 27; /* initialization clocks */
    if (wait_bits(USDHC + 0x2cu, 1u << 27, 0, 100000u) != 0) return sd_init_fail();
    hal_sd_init_sub = 7u;
    hal_sd_init_cmd0 = command(0u, 0u, 0u, 0u);
    if (hal_sd_init_cmd0 == 0xffffffffu) return sd_init_fail();
    hal_sd_init_sub = 8u;
    hal_sd_init_r7 = command(8u, 0x1aau, 1u, 0u);
    if ((hal_sd_init_r7 & 0xfffu) != 0x1aau) return sd_init_fail();
    hal_sd_init_sub = 9u;
    uint32_t ocr = 0u;
    for (unsigned i = 0u; i < 1000u; i++) {
        hal_sd_init_cmd55 = command(55u, 0u, 1u, 0u);
        if (hal_sd_init_cmd55 == 0xffffffffu) return sd_init_fail();
        ocr = command(41u, 0x40ff8000u, 3u, 0u);
        if (ocr == 0xffffffffu) return sd_init_fail();
        if (ocr & 0x80000000u) break;
        if (i == 999u) return sd_init_fail();
    }
    hal_sd_init_sub = 10u;
    hal_sd_init_ocr = ocr;
    if (command(2u, 0u, 2u, 0u) == 0xffffffffu) return sd_init_fail();
    hal_sd_init_sub = 11u;
    uint32_t rca = command(3u, 0u, 1u, 0u);
    if (rca == 0xffffffffu || !(rca >> 16)) return sd_init_fail();
    card_rca = rca >> 16;
    hal_sd_init_rca = card_rca;
    hal_sd_init_sub = 12u;
    if (command(9u, card_rca << 16, 2u, 0u) == 0xffffffffu) return sd_init_fail();
    uint32_t csd[4];
    csd[0] = *reg(USDHC + 0x10u) << 8;
    csd[1] = (*reg(USDHC + 0x14u) << 8) | (*reg(USDHC + 0x10u) >> 24);
    csd[2] = (*reg(USDHC + 0x18u) << 8) | (*reg(USDHC + 0x14u) >> 24);
    csd[3] = (*reg(USDHC + 0x1cu) << 8) | (*reg(USDHC + 0x18u) >> 24);
    hal_sd_init_sub = 13u;
    sector_count = csd_sectors(csd);
    if (!sector_count) return sd_init_fail();
    hal_sd_init_sub = 14u;
    if (command(7u, card_rca << 16, 4u, 0u) == 0xffffffffu ||
        wait_bits(USDHC + 0x24u, PRS_CDIHB, 0, 100000u) != 0) return sd_init_fail();
    high_capacity = (ocr >> 30) & 1u;
    if (!high_capacity && command(16u, 512u, 1u, 0u) == 0xffffffffu) return sd_init_fail();
    card_ready = 1u;
    hal_sd_init_sub = 15u;
    hal_sd_init_rc = 0u;
    sd_clock_hz = 140625u;
    return 0;
}

static int block_address(uint32_t block, uint32_t *address)
{
    if (!hal_sd_ready() || !address || (uint64_t)block >= sector_count ||
        (!high_capacity && block > UINT32_MAX / 512u)) return -1;
    *address = high_capacity ? block : block * 512u;
    return 0;
}

static int transfer(uint32_t block, void *data, int write)
{
    uint32_t address;
    if (active_write || active_multi || !data ||
        block_address(block, &address) != 0) return -1;
    if (wait_bits(USDHC + 0x24u, PRS_CIHB | PRS_CDIHB, 0, 100000u) != 0)
        return -1;
    *reg(USDHC + 0x30u) = 0xffffffffu;
    *reg(USDHC + 0x04u) = (1u << 16) | 512u;
    uint32_t watermark = *reg(USDHC + 0x44u);
    *reg(USDHC + 0x44u) = write ? (watermark & ~0xffu) | 16u :
                                 (watermark & ~(0xffu << 16)) | (16u << 16);
    *reg(USDHC + 0x48u) = (*reg(USDHC + 0x48u) & ~0xb7u) |
                            (write ? 0u : MIX_DTDSEL);
    *reg(USDHC + 0x08u) = address;
    *reg(USDHC + 0x0cu) = ((write ? 24u : 17u) << 24) |
                            XF_DPSEL | (2u << 16) | XF_CCCEN | XF_CICEN;
    hal_sd_last_fail.sub = 1u;
    uint32_t start = (uint32_t)hal_micros();
    for (;;) {
        uint32_t status = *reg(USDHC + 0x30u);
        if (status & (IRQ_CMD_ERR | IRQ_DATA_ERR)) goto fail;
        if (status & IRQ_CC) { *reg(USDHC + 0x30u) = IRQ_CC; break; }
        if ((uint32_t)hal_micros() - start >= 100000u) goto fail;
    }
    uint8_t *bytes = data;
    for (unsigned batch = 0; batch < 8u; batch++) {
        hal_sd_last_fail.sub = 2u + batch;
        uint32_t flag = write ? IRQ_BWR : IRQ_BRR;
        start = (uint32_t)hal_micros();
        for (;;) {
            uint32_t status = *reg(USDHC + 0x30u);
            if (status & IRQ_DATA_ERR) goto fail;
            /* USDHC exposes FIFO readiness in PRES_STATE. The QEMU SDHCI
             * model signals BRR/BWR once per block while real hardware may
             * reassert them at each watermark. Both expose BREN/BWEN. */
            if ((status & flag) || (*reg(USDHC + 0x24u) &
                                    (write ? PRS_BWEN : PRS_BREN))) break;
            if ((uint32_t)hal_micros() - start >= 150000u) goto fail;
        }
        for (unsigned word = 0; word < 16u; word++) {
            unsigned offset = batch * 64u + word * 4u;
            if (write) {
                uint32_t value = (uint32_t)bytes[offset] |
                    ((uint32_t)bytes[offset + 1u] << 8) |
                    ((uint32_t)bytes[offset + 2u] << 16) |
                    ((uint32_t)bytes[offset + 3u] << 24);
                *reg(USDHC + 0x20u) = value;
            } else {
                uint32_t value = *reg(USDHC + 0x20u);
                bytes[offset] = value;
                bytes[offset + 1u] = value >> 8;
                bytes[offset + 2u] = value >> 16;
                bytes[offset + 3u] = value >> 24;
            }
        }
        *reg(USDHC + 0x30u) = flag;
    }
    hal_sd_last_fail.sub = 10u;
    if (wait_bits(USDHC + 0x30u, IRQ_TC, 1, 500000u) != 0) goto fail;
    *reg(USDHC + 0x30u) = IRQ_TC;
    if (write) hal_sd_writes++;
    else hal_sd_reads++;
    return 0;
fail:
    hal_sd_last_fail.irqstat = *reg(USDHC + 0x30u);
    hal_sd_last_fail.prsstat = *reg(USDHC + 0x24u);
    hal_sd_last_fail.block = block;
    hal_sd_last_fail.code = write ? 24u : 17u;
    card_ready = 0u;
    return -1;
}

int hal_sd_read_block(uint32_t block, void *dst) { return transfer(block, dst, 0); }
int hal_sd_write_block(uint32_t block, const void *src)
{
    return transfer(block, (void *)src, 1);
}

/* Keep the command phase separate from FIFO feeding so callers can bound the
 * time spent waiting for card programming between successive step calls. */
int hal_sd_write_block_start(hal_sd_block_t *b, uint32_t block,
                             const void *src, uint32_t budget_us)
{
    uint32_t address;
    if (!b || !src || active_write || active_multi ||
        block_address(block, &address) != 0)
        return -1;
    if (!budget_us) budget_us = 1u;
    uint32_t start = (uint32_t)hal_micros();
    while (*reg(USDHC + 0x24u) & (PRS_CIHB | PRS_CDIHB)) {
        if ((uint32_t)hal_micros() - start >= budget_us) return 1;
    }
    *reg(USDHC + 0x30u) = 0xffffffffu;
    *reg(USDHC + 0x04u) = (1u << 16) | 512u;
    *reg(USDHC + 0x44u) = (*reg(USDHC + 0x44u) & ~0xffu) | 16u;
    if (command(24u, address, 1u, XF_DPSEL) == 0xffffffffu) return -1;
    b->block = block;
    b->words = 0u;
    b->src = (const uint32_t *)src;
    b->started_us = (uint32_t)hal_micros();
    b->state = 1u;
    b->active = 1u;
    active_write = b;
    return 0;
}

static int block_write_fail(hal_sd_block_t *b, uint32_t code)
{
    hal_sd_last_fail.irqstat = *reg(USDHC + 0x30u);
    hal_sd_last_fail.prsstat = *reg(USDHC + 0x24u);
    hal_sd_last_fail.block = b->block;
    hal_sd_last_fail.code = code;
    b->active = 0u;
    active_write = 0;
    card_ready = 0u;
    *reg(USDHC + 0x2cu) |= 1u << 26; /* reset DAT line */
    return -1;
}

int hal_sd_write_block_step(hal_sd_block_t *b, uint32_t budget_us)
{
    if (!b || !b->active) return 0;
    if (active_write != b) return -1;
    if (!budget_us) budget_us = 1u;
    uint32_t start = (uint32_t)hal_micros();
    for (;;) {
        uint32_t status = *reg(USDHC + 0x30u);
        if (status & (IRQ_CMD_ERR | IRQ_DATA_ERR))
            return block_write_fail(b, status);
        if ((uint32_t)hal_micros() - b->started_us >= 500000u)
            return block_write_fail(b, 0xdead0018u);
        if ((uint32_t)hal_micros() - start >= budget_us) return 1;
        if (b->state == 1u) {
            if (!(status & IRQ_BWR) &&
                !(*reg(USDHC + 0x24u) & PRS_BWEN)) continue;
            const uint8_t *src = (const uint8_t *)b->src;
            for (unsigned word = 0u; word < 16u; word++) {
                uint32_t off = b->words * 4u;
                *reg(USDHC + 0x20u) = (uint32_t)src[off] |
                    ((uint32_t)src[off + 1u] << 8) |
                    ((uint32_t)src[off + 2u] << 16) |
                    ((uint32_t)src[off + 3u] << 24);
                b->words++;
            }
            *reg(USDHC + 0x30u) = IRQ_BWR;
            if (b->words == 128u) b->state = 2u;
        } else if (b->state == 2u) {
            if (!(status & IRQ_TC) || (*reg(USDHC + 0x24u) & PRS_CDIHB))
                continue;
            *reg(USDHC + 0x30u) = IRQ_TC;
            b->active = 0u;
            b->state = 3u;
            active_write = 0;
            hal_sd_writes++;
            return 0;
        }
    }
}

void hal_sd_write_block_abort(hal_sd_block_t *b)
{
    if (!b || !b->active || active_write != b) return;
    (void)block_write_fail(b, 0xdead0012u);
}

static int multi_write_fail(hal_sd_multi_t *m, uint32_t code)
{
    hal_sd_last_fail.irqstat = *reg(USDHC + 0x30u);
    hal_sd_last_fail.prsstat = *reg(USDHC + 0x24u);
    hal_sd_last_fail.block = m->block + m->index;
    hal_sd_last_fail.code = code;
    m->active = 0u;
    active_multi = 0;
    card_ready = 0u;
    *reg(USDHC + 0x2cu) |= 1u << 26; /* reset DAT line */
    return -1;
}

int hal_sd_write_multi_start(hal_sd_multi_t *m, uint32_t block, uint32_t count)
{
    uint32_t address;
    hal_sd_last_fail.sub = 20u;
    if (!m || !count || count > 0xffffu || active_write || active_multi ||
        count - 1u > UINT32_MAX - block ||
        block_address(block, &address) != 0 ||
        (uint64_t)block + count > sector_count)
        return -1;
    if (*reg(USDHC + 0x24u) & (PRS_CIHB | PRS_CDIHB)) return 1;
    hal_sd_last_fail.sub = 21u;
    if (hal_sd_multi_use_acmd23) {
        uint32_t response = command(55u, card_rca << 16, 1u, 0u);
        if (response == 0xffffffffu || (response & R1_ERROR_MASK))
            return -1;
        response = command(23u, count, 1u, 0u);
        if (response == 0xffffffffu || (response & R1_ERROR_MASK))
            return -1;
    }
    hal_sd_last_fail.sub = 22u;
    *reg(USDHC + 0x30u) = 0xffffffffu;
    *reg(USDHC + 0x04u) = (count << 16) | 512u;
    *reg(USDHC + 0x44u) = (*reg(USDHC + 0x44u) & ~0xffu) | 16u;
    *reg(USDHC + 0x48u) = (*reg(USDHC + 0x48u) & ~0xb7u) |
                            MIX_BCEN | MIX_MSBSEL |
                            (hal_sd_multi_use_ac12 ? MIX_AC12EN : 0u);
    *reg(USDHC + 0x08u) = address;
    *reg(USDHC + 0x0cu) = (25u << 24) | XF_DPSEL | (2u << 16) |
                            XF_CCCEN | XF_CICEN;
    hal_sd_last_fail.sub = 23u;
    uint32_t start = (uint32_t)hal_micros();
    for (;;) {
        uint32_t status = *reg(USDHC + 0x30u);
        if (status & (IRQ_CMD_ERR | IRQ_DATA_ERR)) {
            hal_sd_last_fail.code = status;
            return -1;
        }
        if (status & IRQ_CC) {
            uint32_t response = *reg(USDHC + 0x10u);
            *reg(USDHC + 0x30u) = IRQ_CC;
            if (response & R1_ERROR_MASK) {
                hal_sd_last_fail.code = response;
                return -1;
            }
            break;
        }
        if ((uint32_t)hal_micros() - start >= 100000u) {
            hal_sd_last_fail.code = 0xdead0019u;
            return -1;
        }
    }
    m->block = block;
    m->count = count;
    m->index = m->words = 0u;
    m->started_us = (uint32_t)hal_micros();
    m->active = m->state = 1u;
    m->cmd12 = 0u;
    active_multi = m;
    return 0;
}

int hal_sd_write_multi_step(hal_sd_multi_t *m, const void *block_src,
                            uint32_t budget_us)
{
    if (!m || !m->active) return 0;
    if (active_multi != m || (m->state == 1u && !block_src)) return -1;
    if (!budget_us) budget_us = 1u;
    uint32_t start = (uint32_t)hal_micros();
    for (;;) {
        uint32_t status = *reg(USDHC + 0x30u);
        if (status & (IRQ_CMD_ERR | IRQ_DATA_ERR))
            return multi_write_fail(m, status);
        if ((uint32_t)hal_micros() - m->started_us >= 5000000u)
            return multi_write_fail(m, 0xdead0019u);
        if ((uint32_t)hal_micros() - start >= budget_us) return 1;
        if (m->state == 1u) {
            if (!(status & IRQ_BWR) &&
                !(*reg(USDHC + 0x24u) & PRS_BWEN)) continue;
            const uint8_t *src = (const uint8_t *)block_src;
            for (unsigned word = 0u; word < 16u; word++) {
                uint32_t off = m->words * 4u;
                *reg(USDHC + 0x20u) = (uint32_t)src[off] |
                    ((uint32_t)src[off + 1u] << 8) |
                    ((uint32_t)src[off + 2u] << 16) |
                    ((uint32_t)src[off + 3u] << 24);
                m->words++;
            }
            *reg(USDHC + 0x30u) = IRQ_BWR;
            if (m->words == 128u) {
                m->index++;
                m->words = 0u;
                if (m->index == m->count) m->state = 2u;
                else return 1; /* caller supplies the next block */
            }
        } else if (m->state == 2u) {
            if (!(status & IRQ_TC) && !m->cmd12) continue;
            if (!hal_sd_multi_use_ac12 && !m->cmd12) {
                if (command(12u, 0u, 4u, 0u) == 0xffffffffu)
                    return multi_write_fail(m, 0xdead0012u);
                m->cmd12 = 1u;
            }
            if (*reg(USDHC + 0x24u) & PRS_CDIHB) continue;
            *reg(USDHC + 0x30u) = IRQ_TC;
            m->active = 0u;
            m->state = 3u;
            active_multi = 0;
            hal_sd_writes += m->count;
            return 0;
        }
    }
}

void hal_sd_write_multi_abort(hal_sd_multi_t *m)
{
    if (!m || !m->active || active_multi != m) return;
    (void)multi_write_fail(m, 0xdead0012u);
}

int hal_sd_read_blocks(uint32_t block, void *dst, uint32_t count)
{
    uint32_t address;
    if (!count) return 0;
    if (count == 1u) return hal_sd_read_block(block, dst);
    if (!dst || count > 0xffffu || active_write || active_multi ||
        count - 1u > UINT32_MAX - block ||
        block_address(block, &address) != 0 ||
        (uint64_t)block + count > sector_count)
        return -1;
    if (wait_bits(USDHC + 0x24u, PRS_CIHB | PRS_CDIHB, 0, 100000u) != 0)
        return -1;
    *reg(USDHC + 0x30u) = 0xffffffffu;
    *reg(USDHC + 0x04u) = (count << 16) | 512u;
    *reg(USDHC + 0x44u) = (*reg(USDHC + 0x44u) & ~(0xffu << 16)) |
                            (16u << 16);
    *reg(USDHC + 0x48u) = (*reg(USDHC + 0x48u) & ~0xb7u) |
                            MIX_DTDSEL | MIX_BCEN | MIX_MSBSEL | MIX_AC12EN;
    *reg(USDHC + 0x08u) = address;
    *reg(USDHC + 0x0cu) = (18u << 24) | XF_DPSEL | (2u << 16) |
                            XF_CCCEN | XF_CICEN;
    hal_sd_last_fail.sub = 30u;
    uint32_t start = (uint32_t)hal_micros();
    for (;;) {
        uint32_t status = *reg(USDHC + 0x30u);
        if (status & (IRQ_CMD_ERR | IRQ_DATA_ERR)) goto fail;
        if (status & IRQ_CC) {
            uint32_t response = *reg(USDHC + 0x10u);
            *reg(USDHC + 0x30u) = IRQ_CC;
            if (response & R1_ERROR_MASK) goto fail;
            break;
        }
        if ((uint32_t)hal_micros() - start >= 100000u) goto fail;
    }
    uint8_t *bytes = (uint8_t *)dst;
    for (uint32_t batch = 0u; batch < count * 8u; batch++) {
        hal_sd_last_fail.sub = 31u;
        start = (uint32_t)hal_micros();
        for (;;) {
            uint32_t status = *reg(USDHC + 0x30u);
            if (status & (IRQ_CMD_ERR | IRQ_DATA_ERR)) goto fail;
            if ((status & IRQ_BRR) || (*reg(USDHC + 0x24u) & PRS_BREN))
                break;
            if ((uint32_t)hal_micros() - start >= 150000u) goto fail;
        }
        for (unsigned word = 0u; word < 16u; word++) {
            uint32_t value = *reg(USDHC + 0x20u);
            uint32_t off = batch * 64u + word * 4u;
            bytes[off] = (uint8_t)value;
            bytes[off + 1u] = (uint8_t)(value >> 8);
            bytes[off + 2u] = (uint8_t)(value >> 16);
            bytes[off + 3u] = (uint8_t)(value >> 24);
        }
        *reg(USDHC + 0x30u) = IRQ_BRR;
    }
    hal_sd_last_fail.sub = 32u;
    start = (uint32_t)hal_micros();
    for (;;) {
        uint32_t status = *reg(USDHC + 0x30u);
        if (status & (IRQ_CMD_ERR | IRQ_DATA_ERR)) goto fail;
        if (status & IRQ_TC) {
            *reg(USDHC + 0x30u) = IRQ_TC;
            hal_sd_reads += count;
            return 0;
        }
        if ((uint32_t)hal_micros() - start >= 500000u) goto fail;
    }
fail:
    hal_sd_last_fail.irqstat = *reg(USDHC + 0x30u);
    hal_sd_last_fail.prsstat = *reg(USDHC + 0x24u);
    hal_sd_last_fail.block = block;
    hal_sd_last_fail.code = 18u;
    *reg(USDHC + 0x2cu) |= 1u << 26; /* reset DAT before CMD12 */
    (void)command(12u, 0u, 4u, 0u);
    card_ready = 0u;
    return -1;
}

int hal_sd_sync(void)
{
    if (active_write || active_multi || !hal_sd_ready()) return -1;
    uint32_t start = (uint32_t)hal_micros();
    do {
        uint32_t response = command(13u, card_rca << 16, 1u, 0u);
        if (response == 0xffffffffu) return -1;
        if ((response & (1u << 8)) && ((response >> 9) & 0xfu) == 4u)
            return 0;
    } while ((uint32_t)hal_micros() - start < 500000u);
    return -1;
}

void hal_sd_stats_reset(void)
{
    hal_sd_writes = hal_sd_reads = 0u;
    hal_sd_wbusy_last_us = hal_sd_wbusy_max_us = hal_sd_wbusy_over250 = 0u;
    hal_sd_rbusy_last_us = hal_sd_rbusy_max_us = hal_sd_rbusy_over100 = 0u;
    for (unsigned i = 0; i < 8u; i++) hal_sd_wbusy_hist[i] = 0u;
}

void hal_sd_timing(hal_sd_timing_t *out)
{
    if (!out) return;
    out->clock_hz = sd_clock_hz;
    out->block_us = (uint32_t)((4096000000ull + sd_clock_hz - 1u) / sd_clock_hz);
    out->cmd_us = 100000u;
    out->read_us = 150000u;
    out->write_us = 500000u;
    out->busy_us = 500000u;
    out->dtocv = 14u;
}
