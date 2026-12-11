/* SPDX-License-Identifier: MIT */
/* Play RT/Play+ SEMC configuration from the stock-derived board timings.
 * Register layout and command sequence cross-checked against the NXP SEMC
 * driver used by Polyend's Tracker CE. The reported timing input is 132 MHz,
 * matching the decoded Play+ configuration, while the root is 96 MHz. */
#include "hal_semc_imx.h"
#include "hal_clock_imx.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this driver"
#endif

#define SEMC_BASE 0x402f0000u
#define SEMC_MCR 0x00u
#define SEMC_IOCR 0x04u
#define SEMC_BMCR0 0x08u
#define SEMC_BMCR1 0x0cu
#define SEMC_BR(n) (0x10u + 4u * (n))
#define SEMC_INTR 0x3cu
#define SEMC_CR0 0x40u
#define SEMC_CR1 0x44u
#define SEMC_CR2 0x48u
#define SEMC_CR3 0x4cu
#define SEMC_IPCR0 0x90u
#define SEMC_IPCR1 0x94u
#define SEMC_IPCR2 0x98u
#define SEMC_IPCMD 0x9cu
#define SEMC_IPTXDAT 0xa0u

static volatile uint32_t *reg(uint32_t base, uint32_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(base + offset);
}

static uint32_t ip_command(uint32_t address, uint32_t code, uint32_t data)
{
    *reg(SEMC_BASE, SEMC_INTR) = 1u; /* W1C old completion. */
    *reg(SEMC_BASE, SEMC_IPCR0) = address;
    if (code == 10u) *reg(SEMC_BASE, SEMC_IPTXDAT) = data;
    *reg(SEMC_BASE, SEMC_IPCMD) = 0xa55a0000u | code;
    uint32_t n;
    for (n = 0u; n < 1000000u; n++)
        if (*reg(SEMC_BASE, SEMC_INTR) & 1u) break;
    if (n == 1000000u) return 1u;
    uint32_t status = *reg(SEMC_BASE, SEMC_INTR);
    *reg(SEMC_BASE, SEMC_INTR) = status & 3u;
    return status & 2u ? 2u : 0u;
}

static uint32_t configure_bank(uint32_t bank, uint32_t address)
{
    /* 16 MiB, 16-bit port, burst 1, 9-bit column, CAS latency 3. */
    *reg(SEMC_BASE, SEMC_BR(bank)) = address | (12u << 1) | 1u;
    *reg(SEMC_BASE, SEMC_CR0) = 1u | (3u << 8) | (3u << 10);
    if (bank == 1u) {
        uint32_t iocr = *reg(SEMC_BASE, SEMC_IOCR);
        *reg(SEMC_BASE, SEMC_IOCR) = (iocr & ~0x27u) | 0x8u;
    } else {
        *reg(SEMC_BASE, SEMC_IOCR) &= ~0x7u;
    }
    /* NXP SEMC_ConvertTiming at the stock nominal 132 MHz input. */
    *reg(SEMC_BASE, SEMC_CR1) = 3u | (3u << 4) | (10u << 8) |
                                 (1u << 13) | (6u << 20);
    *reg(SEMC_BASE, SEMC_CR2) = 10u | (10u << 8) | (10u << 16);
    *reg(SEMC_BASE, SEMC_CR3) = (3u << 8) | (43u << 16) | (44u << 24);
    *reg(SEMC_BASE, SEMC_IPCR1) = 2u;
    *reg(SEMC_BASE, SEMC_IPCR2) = 0u;
    static const uint8_t command[] = { 15u, 12u, 12u, 10u };
    for (uint32_t i = 0u; i < 4u; i++) {
        uint32_t result = ip_command(address, command[i],
                                      i == 3u ? (3u << 4) : 0u);
        if (result != 0u) return 0x300u + bank * 0x10u + i * 2u + result;
    }
    *reg(SEMC_BASE, SEMC_CR3) |= 1u; /* Refresh enable. */
    return 0u;
}

uint32_t hal_semc_imx_init(void)
{
    /* The startup memory test and initial SDRAM clear must see physical RAM.
     * Cache policy is a separate board bring-up step. */
    if (*(volatile uint32_t *)(uintptr_t)0xe000ed14u & (1u << 16))
        return 0x201u;
    uint32_t clock_status = hal_clock_imx_prepare_semc();
    if (clock_status != 0u) return 0x100u + clock_status;

    /* EMC00..38 are the SDRAM bus; EMC41 is CSX0 for the second bank. */
    for (uint32_t pad = 0u; pad <= 38u; pad++) {
        *reg(0x401f8000u, 0x14u + pad * 4u) = 0u;
        uint32_t control = pad == 26u ? 0x10d9u :
                           pad == 27u ? 0x30d1u : 0x10d1u;
        *reg(0x401f8000u, 0x204u + pad * 4u) = control;
    }
    *reg(0x401f8000u, 0xb8u) = 0u;
    *reg(0x401f8000u, 0x2a8u) = 0x10d1u;

    for (uint32_t i = 0u; i < 9u; i++) *reg(SEMC_BASE, SEMC_BR(i)) = 0u;
    *reg(SEMC_BASE, SEMC_MCR) = 1u;
    uint32_t n;
    for (n = 0u; n < 1000000u; n++)
        if ((*reg(SEMC_BASE, SEMC_MCR) & 1u) == 0u) break;
    if (n == 1000000u) return 0x200u;
    *reg(SEMC_BASE, SEMC_MCR) |= 0x1fff0002u;
    *reg(SEMC_BASE, SEMC_BMCR0) = 0u;
    *reg(SEMC_BASE, SEMC_BMCR1) = 0u;
    *reg(SEMC_BASE, SEMC_MCR) &= ~2u;
    uint32_t result = configure_bank(0u, 0x80000000u);
    if (result != 0u) return result;
    return configure_bank(1u, 0x81000000u);
}
