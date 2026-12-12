/* SPDX-License-Identifier: MIT */
/* Play RT/Play+ polled LPI2C1/2 transport. Bus 0 and 2 retain libplay's
 * logical keypad order; on i.MX they select LPI2C1 and LPI2C2. Pin and clock
 * values are matched to the stock Play RT and Play+ initialization traces. */
#include "hal_i2c.h"
#include "hal_debug.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this driver"
#endif

#define LPI2C1 0x403f0000u
#define LPI2C2 0x403f4000u
#define MCR 0x10u
#define MSR 0x14u
#define MCFGR1 0x24u
#define MCFGR2 0x28u
#define MCCR0 0x48u
#define MFCR 0x58u
#define MTDR 0x60u
#define MRDR 0x70u
#define MSR_TDF 0x001u
#define MSR_RDF 0x002u
#define MSR_SDF 0x200u
#define MSR_ERR 0x3c00u
#define MSR_BBF 0x02000000u
#define MRDR_EMPTY 0x4000u
#define I2C_LIMIT 100000u

volatile uint32_t hal_debug_i2c[4];
static uint32_t timeout_us = 500u;
static int ready;

static volatile uint32_t *reg(uint32_t base, uint32_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(base + offset);
}

static uint32_t bus_base(uint8_t bus)
{
    return bus == 0u ? LPI2C1 : (bus == 2u ? LPI2C2 : 0u);
}

static void init_master(uint32_t base)
{
    *reg(base, MCR) = 2u;
    *reg(base, MCR) = 0u;
    *reg(base, MCFGR1) = 0u;
    *reg(base, MCFGR2) = 1u << 24; /* one SDA input filter cycle */
    *reg(base, MFCR) = 0u;
    /* 8 MHz source, approximately 100 kHz on the wire. */
    *reg(base, MCCR0) = 41u | (35u << 8) | (39u << 16) | (19u << 24);
    *reg(base, MSR) = MSR_SDF | MSR_ERR | 0x100u;
    *reg(base, MCR) = 1u;
}

void hal_i2c_init(void)
{
    if (ready) return;
    uint32_t clock = *reg(0x400fc000u, 0x38u);
    clock &= ~(0x40000u | 0x1f80000u);
    *reg(0x400fc000u, 0x38u) = clock | (1u << 18) | (2u << 19);
    *reg(0x400fc000u, 0x70u) |= (3u << 6) | (3u << 8);
    /* Play RT and Play+ stock mux values for the two keypad buses. */
    *reg(0x401f8000u, 0x1e4u) = 2u;
    *reg(0x401f8000u, 0x4ccu) = 0u;
    *reg(0x401f8000u, 0x3d4u) = 0x88b0u;
    *reg(0x401f8000u, 0x100u) = 0x13u;
    *reg(0x401f8000u, 0x4d0u) = 1u;
    *reg(0x401f8000u, 0x2f0u) = 0x88b0u;
    *reg(0x401f8000u, 0x14cu) = 0x12u;
    *reg(0x401f8000u, 0x4d4u) = 1u;
    *reg(0x401f8000u, 0x33cu) = 0x88b0u;
    *reg(0x401f8000u, 0x150u) = 0x12u;
    *reg(0x401f8000u, 0x4d8u) = 1u;
    *reg(0x401f8000u, 0x340u) = 0x88b0u;
    ready = 1;
}

void hal_i2c_set_timeout_us(uint32_t us)
{
    timeout_us = us < 50u ? 50u : (us > 5000u ? 5000u : us);
}

uint32_t hal_i2c_get_timeout_us(void)
{
    return timeout_us;
}

static int wait_status(uint32_t base, uint32_t wanted)
{
    /* Fixed upper bound also works before DWT is initialized. The timeout_us
     * setting tightens this bound for the keypad's 1 ms aggregate budget. */
    uint32_t limit = timeout_us * 200u;
    if (limit > I2C_LIMIT) limit = I2C_LIMIT;
    for (uint32_t i = 0; i < limit; ++i) {
        uint32_t status = *reg(base, MSR);
        if (status & MSR_ERR) return -1;
        if (status & wanted) return 0;
    }
    return -1;
}

static int send(uint32_t base, uint32_t command)
{
    if (wait_status(base, MSR_TDF) != 0) return -1;
    *reg(base, MTDR) = command;
    return 0;
}

static int begin(uint32_t base)
{
    init_master(base);
    return (*reg(base, MSR) & MSR_BBF) ? -1 : 0;
}

static int finish(uint32_t base, int result, uint8_t bus, uint16_t step)
{
    uint32_t msr = *reg(base, MSR);
    *reg(base, MCR) = 2u;
    if (result != 0) {
        hal_debug_i2c[0]++;
        /* Preserve the LPI2C status before reset: bus / MSR low 16 / step.
         * A failed send can be a NACK or a stalled FIFO at the same step. */
        hal_debug_i2c[2] = ((uint32_t)bus << 24) |
                           ((msr & 0xffffu) << 8) | (step & 0xffu);
        hal_debug_i2c[1]++;
        return -1;
    }
    hal_debug_i2c[3]++;
    return 0;
}

static int transfer(uint8_t bus, uint8_t addr7, uint16_t address,
                    int wide_address, uint16_t *value, int wide_value,
                    int is_read)
{
    uint32_t base = bus_base(bus);
    if (!ready) hal_i2c_init();
    if (!base || !value || addr7 < 8u || addr7 > 0x77u) return -1;
    if (begin(base) != 0) return finish(base, -1, bus, 1u);
    if (send(base, (4u << 8) | ((uint32_t)addr7 << 1)) != 0 ||
        (wide_address && send(base, (address >> 8) & 0xffu) != 0) ||
        send(base, address & 0xffu) != 0)
        return finish(base, -1, bus, 2u);
    if (is_read) {
        if (send(base, (4u << 8) | ((uint32_t)addr7 << 1) | 1u) != 0 ||
            send(base, (1u << 8) | (uint32_t)(wide_value ? 1u : 0u)) != 0)
            return finish(base, -1, bus, 3u);
        uint16_t v = 0u;
        for (int i = 0; i < (wide_value ? 2 : 1); ++i) {
            if (wait_status(base, MSR_RDF) != 0) return finish(base, -1, bus, 4u);
            uint32_t raw = *reg(base, MRDR);
            if (raw & MRDR_EMPTY) return finish(base, -1, bus, 5u);
            v = (uint16_t)((v << 8) | (raw & 0xffu));
        }
        *value = v;
    } else {
        if (wide_value && send(base, (*value >> 8) & 0xffu) != 0)
            return finish(base, -1, bus, 6u);
        if (send(base, *value & 0xffu) != 0)
            return finish(base, -1, bus, 7u);
    }
    if (send(base, 2u << 8) != 0 || wait_status(base, MSR_SDF) != 0)
        return finish(base, -1, bus, 8u);
    return finish(base, 0, bus, 0u);
}

int hal_i2c_read_reg(uint8_t bus, uint8_t addr7, uint8_t address, uint8_t *out)
{
    if (!out) return -1;
    uint16_t value = 0u;
    int rc = transfer(bus, addr7, address, 0, &value, 0, 1);
    if (rc == 0) *out = (uint8_t)value;
    return rc;
}

int hal_i2c_write_reg(uint8_t bus, uint8_t addr7, uint8_t address, uint8_t value)
{
    uint16_t word = value;
    return transfer(bus, addr7, address, 0, &word, 0, 0);
}

int hal_i2c_read_reg16(uint8_t bus, uint8_t addr7, uint16_t address, uint16_t *out)
{
    return transfer(bus, addr7, address, 1, out, 1, 1);
}

int hal_i2c_write_reg16(uint8_t bus, uint8_t addr7, uint16_t address, uint16_t value)
{
    uint16_t word = value;
    return transfer(bus, addr7, address, 1, &word, 1, 0);
}
