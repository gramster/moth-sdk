/* SPDX-License-Identifier: MIT */
#include "hal_sgtl5000.h"
#include <stdio.h>

static uint16_t regs[0x101];
static uint16_t writes[32];
static unsigned write_count, delay_count, control_count;
static uint16_t fail_reg;
static int failures;

static void check(int value, const char *message)
{
    if (!value) { ++failures; printf("FAIL: %s\n", message); }
}

int hal_i2c_read_reg16(uint8_t bus, uint8_t address, uint16_t reg,
                       uint16_t *value)
{
    if (bus != 0u || address != 0x0au || reg > 0x100u) return -1;
    *value = regs[reg];
    return 0;
}

int hal_i2c_write_reg16(uint8_t bus, uint8_t address, uint16_t reg,
                        uint16_t value)
{
    if (bus != 0u || address != 0x0au || reg > 0x100u || reg == fail_reg)
        return -1;
    regs[reg] = value;
    writes[write_count++] = reg;
    return 0;
}

static void delay(uint32_t ms, void *context)
{
    (void)context;
    check(ms == (delay_count ? 400u : 5u), "delay order");
    ++delay_count;
}

static void control(int high, void *context)
{
    (void)context;
    check(high == (control_count == 1u ? 0 : 1), "control pin order");
    ++control_count;
}

int main(void)
{
    hal_sgtl5000_t codec;
    hal_sgtl5000_bind(&codec, 0u, 0x0au);
    regs[0] = 0x1234u;
    check(hal_sgtl5000_prepare_muted(&codec, 32u, delay, control, 0)
          == HAL_SGTL5000_BAD_ID, "wrong chip rejected");
    check(write_count == 0u && !codec.prepared, "no writes for wrong chip");
    regs[0] = 0xa011u;
    control_count = 0u;
    check(hal_sgtl5000_prepare_muted(&codec, 32u, delay, control, 0)
          == 0, "valid chip prepared");
    check(codec.prepared && regs[0x24u] == 0x0136u,
          "outputs remain muted");
    check(regs[0x06u] == 0x0130u && regs[0x0au] == 0x0070u,
          "32 Fs I2S pass through route");
    check(write_count == 17u && writes[10] == 0x0006u,
          "stock derived register order");
    check(delay_count == 2u && control_count == 3u,
          "setup delays and control pin");
    check(hal_sgtl5000_enable_headphones(&codec, 0x17u)
          == HAL_SGTL5000_INVALID, "unsafe gain rejected");
    check(hal_sgtl5000_enable_headphones(&codec, 0x40u) == 0 &&
          regs[0x24u] == 0x0126u && regs[0x22u] == 0x4040u,
          "explicit headphone enable");
    check(hal_sgtl5000_mute_headphones(&codec) == 0 &&
          regs[0x24u] == 0x0136u && regs[0x22u] == 0x7f7fu,
          "headphones muted again");
    fail_reg = 0x0006u;
    delay_count = 0u;
    check(hal_sgtl5000_prepare_muted(&codec, 64u, delay, 0, 0)
          == HAL_SGTL5000_IO && !codec.prepared &&
          codec.failed_register == fail_reg && regs[0x24u] == 0x0137u,
          "write failure rolls back to mute");
    printf("SGTL5000: %d failures\n", failures);
    return failures != 0;
}
