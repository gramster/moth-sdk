/* SPDX-License-Identifier: MIT */
/* FT81x display bus on Play RT and Play+: LPSPI3, GPIO1_IO13 power-down,
 * GPIO1_IO28 chip select. Pin and clock settings follow stock traces. */
#include "hal_eve_bus_imx.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for the i.MX EVE bus"
#endif

#define CCM_BASE 0x400fc000u
#define ANALOG_BASE 0x400d8000u
#define GPIO1_BASE 0x401b8000u
#define LPSPI3_BASE 0x4039c000u
#define EVE_PD (1u << 13)
#define EVE_CS (1u << 28)

static uint32_t status = 1u;
volatile uint32_t hal_spi2_timeouts;

static volatile uint32_t *reg(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}

static int clock_ready(void)
{
    uint32_t pll = *reg(ANALOG_BASE + 0x30u);
    uint32_t pfd = *reg(ANALOG_BASE + 0x100u);
    return (pll & 0x80002001u) == 0x80002001u &&
           (pll & 0x00011000u) == 0u &&
           (pfd & 0x00ff0000u) == ((33u << 16) | 0x00400000u);
}

uint32_t hal_eve_bus_imx_status(void) { return status; }

uint32_t hal_eve_bus_imx_init(void)
{
    if (!clock_ready()) { status = 1u; return status; }
    uint32_t root = *reg(CCM_BASE + 0x18u);
    if ((root & 0x1c000030u) != ((4u << 26) | (3u << 4))) {
        /* LPSPI3/4 share a root. Never retune an initialized LED bus. */
        if ((*reg(CCM_BASE + 0x6cu) & (3u << 6)) != 0u) {
            status = 2u;
            return status;
        }
        *reg(CCM_BASE + 0x18u) = (root & ~0x1c000030u) |
                                  (4u << 26) | (3u << 4);
    }
    *reg(CCM_BASE + 0x6cu) |= (3u << 4) | (3u << 26); /* LPSPI3, DMA */

    *reg(GPIO1_BASE + 0x00u) |= EVE_PD | EVE_CS;
    *reg(GPIO1_BASE + 0x04u) |= EVE_PD | EVE_CS;
    *reg(0x401f80bcu) = 7u; /* AD_B0_00 LPSPI3 SCK */
    *reg(0x401f80c0u) = 7u; /* AD_B0_01 LPSPI3 SDO */
    *reg(0x401f80c4u) = 7u; /* AD_B0_02 LPSPI3 SDI */
    *reg(0x401f8510u) = 0u;
    *reg(0x401f8518u) = 0u;
    *reg(0x401f8514u) = 0u;
    *reg(0x401f82acu) = 0x1099u;
    *reg(0x401f82b0u) = 0x1099u;
    *reg(0x401f82b4u) = 0x1099u;
    *reg(0x401f80f0u) = 5u; /* AD_B0_13 GPIO1_IO13 PD */
    *reg(0x401f82e0u) = 0x10b8u;
    *reg(0x401f812cu) = 5u; /* AD_B1_12 GPIO1_IO28 CS */
    *reg(0x401f831cu) = 0x1099u;

    *reg(LPSPI3_BASE + 0x10u) = 0u;
    *reg(LPSPI3_BASE + 0x10u) = 0x302u;
    *reg(LPSPI3_BASE + 0x10u) = 0u;
    *reg(LPSPI3_BASE + 0x24u) = 1u; /* master */
    *reg(LPSPI3_BASE + 0x40u) = 0x10101020u; /* conservative startup */
    *reg(LPSPI3_BASE + 0x58u) = 0u;
    *reg(LPSPI3_BASE + 0x60u) = (2u << 27) | 7u;
    *reg(LPSPI3_BASE + 0x10u) = 1u;
    status = 0u;
    return 0u;
}

void hal_eve_bus_imx_fast_mode(void)
{
    if (status) return;
    /* The panel is initialized at the slow probe rate. With the selected
     * 57.6 MHz root, SCKDIV=4 gives 9.6 MHz for display command streams.
     * Stop LPSPI3 with CS high before changing the timing register. */
    *reg(GPIO1_BASE) |= EVE_CS;
    *reg(LPSPI3_BASE + 0x10u) = 0u;
    *reg(LPSPI3_BASE + 0x40u) = 0x04040404u;
    *reg(LPSPI3_BASE + 0x60u) = 7u;
    *reg(LPSPI3_BASE + 0x10u) = 1u;
}

static void delay_cycles(uint32_t count)
{
    for (volatile uint32_t i = 0u; i < count; i++) {
        __asm volatile("nop");
    }
}

void hal_eve_bus_imx_power_cycle(void)
{
    if (status) return;
    delay_cycles(20000000u);
    *reg(GPIO1_BASE) &= ~EVE_PD;
    delay_cycles(20000000u);
    *reg(GPIO1_BASE) |= EVE_PD;
    delay_cycles(40000000u);
}

void hal_eve_bus_imx_cs_low(void)
{
    *reg(GPIO1_BASE) &= ~EVE_CS;
}

void hal_eve_bus_imx_cs_high(void)
{
    *reg(GPIO1_BASE) |= EVE_CS;
    delay_cycles(20u);
}

uint8_t hal_eve_bus_imx_xfer(uint8_t value)
{
    if (status) return 0xffu;
    uint32_t tries = 1000000u;
    while ((*reg(LPSPI3_BASE + 0x5cu) & 0x1fu) != 0u && --tries) { }
    if (!tries) { status = 3u; hal_spi2_timeouts++; return 0xffu; }
    tries = 32u;
    while ((*reg(LPSPI3_BASE + 0x5cu) & (0x1fu << 16)) != 0u && --tries) {
        (void)*reg(LPSPI3_BASE + 0x74u);
    }
    if (!tries) { status = 3u; hal_spi2_timeouts++; return 0xffu; }
    *reg(LPSPI3_BASE + 0x64u) = value;
    tries = 1000000u;
    while ((*reg(LPSPI3_BASE + 0x5cu) & (0x1fu << 16)) == 0u && --tries) { }
    if (!tries) { status = 3u; hal_spi2_timeouts++; return 0xffu; }
    uint8_t result = (uint8_t)*reg(LPSPI3_BASE + 0x74u);
    tries = 1000000u;
    while ((*reg(LPSPI3_BASE + 0x14u) & 0x1000000u) != 0u && --tries) { }
    if (!tries) { status = 3u; hal_spi2_timeouts++; }
    return result;
}

void hal_eve_bus_imx_host_command(uint8_t command)
{
    hal_eve_bus_imx_cs_low();
    (void)hal_eve_bus_imx_xfer(command);
    (void)hal_eve_bus_imx_xfer(0u);
    (void)hal_eve_bus_imx_xfer(0u);
    hal_eve_bus_imx_cs_high();
}

uint8_t hal_eve_bus_imx_read8(uint32_t address)
{
    hal_eve_bus_imx_cs_low();
    (void)hal_eve_bus_imx_xfer((uint8_t)(address >> 16) & 0x3fu);
    (void)hal_eve_bus_imx_xfer((uint8_t)(address >> 8));
    (void)hal_eve_bus_imx_xfer((uint8_t)address);
    (void)hal_eve_bus_imx_xfer(0u);
    uint8_t value = hal_eve_bus_imx_xfer(0u);
    hal_eve_bus_imx_cs_high();
    return value;
}

void hal_eve_bus_imx_write(uint32_t address, uint32_t value, unsigned bytes)
{
    hal_eve_bus_imx_cs_low();
    (void)hal_eve_bus_imx_xfer(0x80u | ((uint8_t)(address >> 16) & 0x3fu));
    (void)hal_eve_bus_imx_xfer((uint8_t)(address >> 8));
    (void)hal_eve_bus_imx_xfer((uint8_t)address);
    for (unsigned i = 0u; i < bytes; i++)
        (void)hal_eve_bus_imx_xfer((uint8_t)(value >> (8u * i)));
    hal_eve_bus_imx_cs_high();
}
