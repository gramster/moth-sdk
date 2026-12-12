/* SPDX-License-Identifier: MIT */
/* One missing TCA8418 must not disable the keypad on the other bus. */
#include "play_hal.h"
#include "hal_i2c.h"
#include "hal_keypad.h"
#include "hal_debug.h"
#include <assert.h>
#include <stdio.h>

volatile uint32_t hal_debug_i2c[4];
static uint32_t now_ms;
static unsigned right_count_reads;
static unsigned events;

uint32_t hal_millis(void) { return now_ms; }
void hal_i2c_init(void) { }
void hal_keypad_reset_imx(void) { }

int hal_i2c_write_reg(uint8_t bus, uint8_t addr, uint8_t reg, uint8_t value)
{
    (void)addr;
    (void)reg;
    (void)value;
    if (bus == 0u) {
        hal_debug_i2c[2] = 0x00040007u;
        return -1;
    }
    return 0;
}

int hal_i2c_read_reg(uint8_t bus, uint8_t addr, uint8_t reg, uint8_t *value)
{
    (void)addr;
    if (bus != 2u) return -1;
    if (reg == 0x01u) *value = 0xb9u;
    else if (reg == 0x03u) {
        right_count_reads++;
        *value = right_count_reads == 1u ? 1u : 0u;
    } else if (reg == 0x04u) *value = 0x81u;
    else *value = 0u;
    return 0;
}

int hal_keypad_decode(uint8_t chip, uint8_t code, uint8_t pressed,
                      uint16_t *pad)
{
    assert(chip == 1u && code == 1u && pressed == 1u);
    *pad = 42u;
    return 1;
}

void hal_input_push(uint8_t type, uint8_t id, int16_t value)
{
    assert(type == HAL_EV_PAD && id == 42u && value == 1);
    events++;
}

int main(void)
{
    hal_keypad_status_t state;
    hal_keypad_init();
    hal_keypad_get_status(&state);
    assert(state.ready == 0u && state.cfg[0] == 0u && state.cfg[1] == 0xb9u);
    assert(state.last_error == 0x00040007u);
    assert(hal_keypad_poll() == 1);
    assert(events == 1u && right_count_reads == 1u);
    now_ms = 10u;
    assert(hal_keypad_poll() == 0 && right_count_reads == 1u);
    now_ms = 20u;
    assert(hal_keypad_poll() == 0 && right_count_reads == 2u);
    puts("M7 partial keypad polling passed");
    return 0;
}
