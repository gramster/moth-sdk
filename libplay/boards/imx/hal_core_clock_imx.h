/* SPDX-License-Identifier: MIT */
/* Play RT and Play+ runtime transition. The caller has verified 528 MHz.
 * Execute in ITCM before timer calibration, interrupts and DMA. */
#pragma once
#include <stdint.h>

#ifndef IMX_CLOCK_REG
#define IMX_CLOCK_REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define IMX_CLOCK_SYNC() __asm volatile ("dsb\n isb" ::: "memory")
#endif
#define P_CACRR IMX_CLOCK_REG(0x400fc010u)
#define P_CBCDR IMX_CLOCK_REG(0x400fc014u)
#define P_CBCMR IMX_CLOCK_REG(0x400fc018u)
#define P_CSCMR1 IMX_CLOCK_REG(0x400fc01cu)
#define P_CDHIPR IMX_CLOCK_REG(0x400fc048u)
#define P_CCGR6 IMX_CLOCK_REG(0x400fc080u)
#define P_ARM IMX_CLOCK_REG(0x400d8000u)
#define P_USB IMX_CLOCK_REG(0x400d8010u)
#define P_SYS IMX_CLOCK_REG(0x400d8030u)
#define P_DC0 IMX_CLOCK_REG(0x40080000u)
#define P_DC3 IMX_CLOCK_REG(0x4008000cu)
#define P_PERIPH_ALT (1u << 25)
#define P_ARM_MUX (3u << 18)
#define P_LOCK (1u << 31)

static __attribute__((always_inline)) inline int
imx_clock_wait(volatile uint32_t *reg, uint32_t mask, uint32_t required)
{
    for (unsigned n = 0; n < 1000000u; ++n)
        if ((*reg & mask) == required) return 1;
    return 0;
}

#if defined(__arm__) || defined(__thumb__)
__attribute__((section(".ramfunc.core_clock"),noinline))
#endif
static int imx_try_600mhz(void)
{
    uint32_t div = P_CBCDR, mux = P_CBCMR;
    /* PLL1 1056/2, AHB /1, IPG /4, SEMC on PLL2 PFD2 /3, independent
     * FlexSPI. Check both backup clocks before disconnecting PLL1. */
    if ((div & 0x02071fc0u) != 0x20340u || (mux & P_ARM_MUX) != P_ARM_MUX ||
        (P_CACRR & 7u) != 1u || (P_ARM & 0x8001307fu) != 0x80002058u ||
        (P_SYS & 0x80013001u) != 0x80002001u || P_CDHIPR ||
        (P_CSCMR1 >> 29 & 3u) != 3u || (P_USB & 0x80013001u) != 0x80003000u) return 0;

    uint32_t gates = P_CCGR6;
    int ready = 0;
    P_CCGR6 = gates | (1u << 6);
    IMX_CLOCK_SYNC();
    uint32_t dc = P_DC3;
    if ((dc & 31u) != 14u || !(P_DC0 & P_LOCK)) goto done;
    /* Raise the target from 1.15 V to 1.25 V before increasing frequency. */
    P_DC3 = (dc & ~31u) | 18u;
    IMX_CLOCK_SYNC();
    if (!imx_clock_wait(&P_DC0, P_LOCK, P_LOCK) || (P_DC3 & 31u) != 18u) {
        goto restore_voltage;
    }

    /* Prepare the inactive USB PLL /4 path at 120 MHz. */
    uint32_t temp = (div & ~0x38000000u) | 0x18000000u;
    uint32_t alt = mux & ~0x3000u;
    if (temp != div) P_CBCDR = temp;
    if (alt != mux) P_CBCMR = alt;
    IMX_CLOCK_SYNC();
    if (!imx_clock_wait(&P_CDHIPR, 8u, 0) || P_CBCMR != alt || P_CBCDR != temp) {
        goto restore_voltage;
    }
    P_CBCDR |= P_PERIPH_ALT;
    IMX_CLOCK_SYNC();
    if (!imx_clock_wait(&P_CDHIPR, 32u, 0) || !(P_CBCDR & P_PERIPH_ALT)) {
        goto restore_voltage;
    }

    /* 24 MHz * 100 / 2 = 1200 MHz. Keep ARM /2, AHB /1, IPG /4. */
    P_ARM = 1u << 12;
    P_ARM = 0x2064u;
    ready = imx_clock_wait(&P_ARM, 0x8001307fu, 0x80002064u) &&
            (P_CACRR & 7u) == 1u;
    if (!ready) {
        /* Select the independent 528 MHz PLL2 if PLL1 did not lock. */
        P_CBCMR &= ~P_ARM_MUX;
        if (P_CBCMR & P_ARM_MUX) goto done;
    }
    P_CBCDR &= ~P_PERIPH_ALT;
    IMX_CLOCK_SYNC();
    if (!imx_clock_wait(&P_CDHIPR, 32u, 0) || (P_CBCDR & P_PERIPH_ALT)) {
        ready = 0;
        goto done; /* Never lower voltage with an uncertain active rate. */
    }
    if (ready) goto done;
restore_voltage:
    P_DC3 = dc;
    IMX_CLOCK_SYNC();
done:
    P_CCGR6 = gates;
    IMX_CLOCK_SYNC();
    return ready;
}
