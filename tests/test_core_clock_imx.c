/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <string.h>

static uint32_t ccm[33], pll, sys, usb, dc0, dc3;
static int can_lock;
static volatile uint32_t *mock_reg(uint32_t addr)
{
    switch (addr) {
    case 0x400d8000u:
        if (pll == 0x2064u) {
            assert(ccm[0x14/4] == 0x1a020340u);
            assert((ccm[0x18/4] & 0x3000u) == 0);
            assert((dc3 & 31u) == 18u);
            if (can_lock) pll |= 1u << 31;
        }
        return &pll;
    case 0x400d8010u: return &usb;
    case 0x400d8030u: return &sys;
    case 0x40080000u: return &dc0;
    case 0x4008000cu: return &dc3;
    default:
        assert(addr >= 0x400fc000u && addr <= 0x400fc080u);
        return &ccm[(addr - 0x400fc000u)/4];
    }
}

#define IMX_CLOCK_REG(addr) (*mock_reg(addr))
#define IMX_CLOCK_SYNC() ((void)0)
#include "../libplay/boards/imx/hal_core_clock_imx.h"

static void initial(void)
{
    memset(ccm, 0, sizeof ccm);
    P_CBCDR = 0x20340u;
    P_CBCMR = 0x100c9030u;
    P_CACRR = 1;
    P_CSCMR1 = 3u << 29;
    pll = 0x80002058u;
    sys = 0x80002001u;
    usb = 0x80003000u;
    dc0 = P_LOCK;
    dc3 = 0x1000eu;
    can_lock = 1;
}

int main(void)
{
    initial();
    P_CSCMR1 = 0;
    assert(!imx_try_600mhz());
    P_CSCMR1 = 3u << 29;
    usb |= 1u << 16;
    assert(!imx_try_600mhz());
    usb = 0;
    assert(!imx_try_600mhz());
    usb = 0x80003000u;
    P_CDHIPR = 32u;
    assert(!imx_try_600mhz());
    P_CDHIPR = 0;
    dc0 = 0;
    assert(!imx_try_600mhz());
    assert(dc3 == 0x1000eu && pll == 0x80002058u && P_CCGR6 == 0);
    dc0 = P_LOCK;
    assert(imx_try_600mhz());
    assert(dc3 == 0x10012u && pll == 0x80002064u && P_CACRR == 1);
    assert(P_CBCDR == 0x18020340u && P_CBCMR == 0x100c8030u && P_CCGR6 == 0);
    initial();
    can_lock = 0;
    assert(!imx_try_600mhz());
    assert(P_CBCDR == 0x18020340u && P_CBCMR == 0x10008030u && dc3 == 0x1000eu);
    return 0;
}
