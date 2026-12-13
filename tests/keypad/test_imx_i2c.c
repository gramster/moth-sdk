/* SPDX-License-Identifier: MIT */
/* Simulate preemption exactly between the status and elapsed-time reads. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>

static uint32_t regs[32], final_status, final_count, checks;
static volatile uint32_t *mock_reg(uint32_t base, uint32_t offset)
{
    assert(base == 0x403f0000u && offset < sizeof regs);
    return &regs[offset / 4u];
}
#define LIBPLAY_I2C_TEST_REG mock_reg
#include "../../libplay/boards/imx/hal_i2c_imx.c"

void hal_deadline_start(hal_deadline_t *d, uint32_t us)
{
    d->cycles = us;
}
int hal_deadline_expired(const hal_deadline_t *d)
{
    assert(d->cycles == 1000u);
    checks++;
    regs[MSR / 4] = final_status;
    regs[MFSR / 4] = final_count;
    return 1;
}

int main(void)
{
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t wanted = i ? MSR_SDF : MSR_RDF;
        regs[MSR / 4] = 0;
        final_status = i ? 0x301u : 0x103u;
        assert(wait_status(LPI2C1, wanted) == 0);
        regs[MSR / 4] = 0;
        final_status |= 0x400u;
        assert(wait_status(LPI2C1, wanted) < 0);
        regs[MSR / 4] = final_status = 0;
        assert(wait_status(LPI2C1, wanted) < 0);
    }
    regs[MFSR / 4] = 4;
    final_count = 3;
    assert(wait_tx_room(LPI2C1) == 0);
    regs[MFSR / 4] = final_count = 4;
    assert(wait_tx_room(LPI2C1) < 0);
    final_status = 0x400u;
    final_count = 0;
    assert(wait_tx_room(LPI2C1) < 0);
    assert(checks == 9);
    puts("M7 I2C deadline races passed");
}
