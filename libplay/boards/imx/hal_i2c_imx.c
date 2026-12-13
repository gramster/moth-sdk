/* SPDX-License-Identifier: MIT */
/* Play RT/Play+ polled LPI2C1/2 transport. Bus 0 and 2 retain libplay's
 * logical keypad order; on i.MX they select LPI2C1 and LPI2C2. Pin and clock
 * values are matched to the stock Play RT and Play+ initialization traces. */
#include "hal_i2c.h"
#include "hal_debug.h"
#include "hal_timer.h"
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
#define MFSR 0x5cu
#define MTDR 0x60u
#define MRDR 0x70u
#define MSR_RDF 0x002u
#define MSR_SDF 0x200u
#define MSR_ERR 0x3c00u
#define MSR_BBF 0x02000000u
#define MFSR_TXCOUNT 0x7u
#define MRDR_EMPTY 0x4000u
#define I2C_LIMIT 100000u

volatile uint32_t hal_debug_i2c[4];
/* The physical keypads can finish a read or STOP after the old 500 us
 * deadline. Keep the wait bounded, but allow the measured completion time. */
static uint32_t timeout_us = 1000u;
static int ready;
static uint8_t master_initialized[2];

#ifndef LIBPLAY_I2C_TEST_REG
static volatile uint32_t *reg(uint32_t base, uint32_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(base + offset);
}
#else
#define reg LIBPLAY_I2C_TEST_REG
#endif

static uint32_t bus_base(uint8_t bus)
{
    return bus == 0u ? LPI2C1 : (bus == 2u ? LPI2C2 : 0u);
}

static void init_master(uint32_t base)
{
    *reg(base, MCR) = 2u;
    *reg(base, MCR) = 0u;
    *reg(base, MCFGR1) = 0u;
    *reg(base, MCFGR2) = 0u; /* stock Play+ leaves the SDA/SCL filters off */
    *reg(base, MFCR) = 0u;
    /* RT/Play+ I2C wrappers override the generic 400 kHz divider after
     * LPI2C_MasterInit: LO=11, HI=2, SETHOLD=4, DATAVD=2. */
    *reg(base, MCCR0) = 0x0204020bu;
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
    /* Board setup uses ALT2, but the later RT/Play+ LPI2C1 wrapper
     * selects ALT2 with SION. Without the input path the master can queue
     * START/DATA/STOP while never completing the transfer. */
    *reg(0x401f8000u, 0x1e4u) = 0x12u;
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
    /* A peripheral read can take far longer than a core instruction when a
     * bus is stalled. Count elapsed core cycles, not register reads. Retain
     * the iteration cap as a fallback if the cycle clock is unavailable. */
    hal_deadline_t deadline;
    hal_deadline_start(&deadline, timeout_us);
    for (uint32_t i = 0; i < I2C_LIMIT; ++i) {
        uint32_t status = *reg(base, MSR);
        if (status & MSR_ERR) return -1;
        if (status & wanted) return 0;
        if (hal_deadline_expired(&deadline)) {
            /* An audio IRQ between MSR and the timer can consume the
             * entire timeout while the peripheral finishes normally. */
            status = *reg(base, MSR);
            return (status & MSR_ERR) == 0 && (status & wanted) ? 0 : -1;
        }
    }
    return -1;
}

static int wait_tx_room(uint32_t base)
{
    /* Stock's LPI2C_MasterWaitForTxReady checks MFSR.TXCOUNT against the
     * four-entry FIFO capacity. MSR.TDF with TXWATER=0 only reports an
     * entirely empty FIFO and can stall the command stream between bytes. */
    hal_deadline_t deadline;
    hal_deadline_start(&deadline, timeout_us);
    for (uint32_t i = 0; i < I2C_LIMIT; ++i) {
        if (*reg(base, MSR) & MSR_ERR) return -1;
        if ((*reg(base, MFSR) & MFSR_TXCOUNT) < 4u) return 0;
        if (hal_deadline_expired(&deadline)) {
            if (*reg(base, MSR) & MSR_ERR) return -1;
            return (*reg(base, MFSR) & MFSR_TXCOUNT) < 4u ? 0 : -1;
        }
    }
    return -1;
}

static int send(uint32_t base, uint32_t command)
{
    if (wait_tx_room(base) != 0) return -1;
    *reg(base, MTDR) = command;
    return 0;
}

static int begin(uint32_t base)
{
    unsigned slot = base == LPI2C1 ? 0u : 1u;
    if (!master_initialized[slot]) {
        init_master(base);
        master_initialized[slot] = 1u;
    }
    if (*reg(base, MSR) & MSR_BBF) return -1;
    /* Stock clears sticky transfer flags at the start of each operation. */
    *reg(base, MSR) = MSR_SDF | MSR_ERR | 0x100u;
    return 0;
}

static int finish(uint32_t base, int result, uint8_t bus, uint16_t step)
{
    uint32_t msr = *reg(base, MSR);
    uint32_t tx_count = *reg(base, MFSR) & MFSR_TXCOUNT;
    if (result != 0) {
        *reg(base, MCR) = 2u;
        master_initialized[base == LPI2C1 ? 0u : 1u] = 0u;
        hal_debug_i2c[0]++;
        /* Preserve status before reset: TXCOUNT [31:28], logical bus
         * [27:24], MSR low 16 [23:8], and transfer step [7:0]. */
        hal_debug_i2c[2] = (tx_count << 28) | ((uint32_t)bus << 24) |
                           ((msr & 0xffffu) << 8) | (step & 0xffu);
        hal_debug_i2c[1]++;
        return -1;
    }
    /* The stock driver leaves the master enabled after a completed STOP. */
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
