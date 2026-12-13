/* SPDX-License-Identifier: MIT */
/* One missing TCA8418 must not disable the keypad on the other bus. */
#include "play_hal.h"
#include "hal_i2c.h"
#include "hal_keypad.h"
#include "hal_debug.h"
#include "hal_timer.h"
#include <assert.h>
#include <stdio.h>

volatile uint32_t hal_debug_i2c[4];
static uint32_t now_ms;
static uint32_t now_us;
static uint32_t io_cost_us;
static unsigned right_count_reads;
static unsigned left_count_reads;
static unsigned right_pending_events = 1u;
static unsigned left_pending_events = 1u;
static unsigned left_online;
static unsigned events;
static unsigned idle_clear_writes[2];
static uint32_t mock_irq_flags;
static uint32_t mock_irq_count;

uint32_t hal_millis(void) { return now_ms; }
void hal_deadline_start(hal_deadline_t *d, uint32_t timeout_us)
{
    d->start = now_ms * 1000u + now_us;
    d->cycles = timeout_us;
}
int hal_deadline_expired(const hal_deadline_t *d)
{
    return now_ms * 1000u + now_us - d->start >= d->cycles;
}
void hal_i2c_init(void) { }
void hal_keypad_reset_imx(void) { }
void hal_keypad_irq_init_imx(void)
{
    mock_irq_flags = mock_irq_count = 0u;
}
uint32_t hal_keypad_irq_take_imx(void)
{
    uint32_t flags = mock_irq_flags;
    mock_irq_flags = 0u;
    return flags;
}
uint32_t hal_keypad_irq_count_imx(void) { return mock_irq_count; }

int hal_i2c_write_reg(uint8_t bus, uint8_t addr, uint8_t reg, uint8_t value)
{
    (void)addr;
    (void)value;
    if (reg == 0x02u) idle_clear_writes[bus == 2u ? 1u : 0u]++;
    now_us += io_cost_us;
    if (bus == 0u && !left_online) {
        hal_debug_i2c[2] = 0x00040007u;
        return -1;
    }
    return 0;
}

int hal_i2c_read_reg(uint8_t bus, uint8_t addr, uint8_t reg, uint8_t *value)
{
    (void)addr;
    now_us += io_cost_us;
    if (bus != 2u && (bus != 0u || !left_online)) return -1;
    if (reg == 0x01u) *value = 0xb9u;
    else if (reg == 0x03u) {
        if (bus == 2u) {
            right_count_reads++;
            *value = (uint8_t)right_pending_events;
        } else {
            left_count_reads++;
            *value = (uint8_t)left_pending_events;
        }
    } else if (reg == 0x04u) {
        unsigned *pending = bus == 2u ? &right_pending_events
                                      : &left_pending_events;
        assert(*pending != 0u);
        --*pending;
        *value = 0x81u;
    }
    else *value = 0u;
    return 0;
}

int hal_keypad_decode(uint8_t chip, uint8_t code, uint8_t pressed,
                      uint16_t *pad)
{
    assert((chip == 0u || chip == 1u) && code == 1u && pressed == 1u);
    *pad = chip == 0u ? 24u : 42u;
    return 1;
}

void hal_input_push(uint8_t type, uint8_t id, int16_t value)
{
    assert(type == HAL_EV_PAD && (id == 24u || id == 42u) && value == 1);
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
    left_online = 1u;
    now_ms = 1000u;
    assert(hal_keypad_poll() == 1 && left_count_reads == 1u);
    hal_keypad_get_status(&state);
    assert(state.ready == 1u && state.cfg[0] == 0xb9u);
    assert(events == 2u);
    /* A backed-up FIFO cannot monopolize a pass. The next pass starts with
     * the other chip so both halves of the pad grid remain responsive. */
    right_pending_events = left_pending_events = 4u;
    io_cost_us = 300u;
    now_ms = 1001u;
    assert(hal_keypad_poll() == 0 && right_pending_events == 4u &&
           left_pending_events == 4u);
    mock_irq_flags = 1u << 30;
    mock_irq_count++;
    now_ms = 1002u;
    assert(hal_keypad_poll() == 4);
    assert(right_pending_events == 0u && left_pending_events == 4u);
    /* The first pass exhausted its budget before reaching the left FIFO.
     * It must drain on the next pass without requiring a second GPIO edge. */
    now_ms = 1004u;
    assert(hal_keypad_poll() == 4);
    assert(left_pending_events == 0u);
    hal_keypad_get_status(&state);
    assert(state.deadline_hits >= 2u);
    assert(state.irqs == 1u && state.int_state == 2u);
    /* Empty polls should not write INT_STAT on every pass. A periodic
     * clear still recovers sticky non-FIFO status. */
    io_cost_us = 0u;
    unsigned left_clears = idle_clear_writes[0];
    unsigned right_clears = idle_clear_writes[1];
    now_ms = 1006u;
    assert(hal_keypad_poll() == 0);
    /* Both drains ended at their deadlines after the last FIFO read.
     * Neither chip should need another edge to deassert INT. */
    assert(idle_clear_writes[0] == left_clears + 1u &&
           idle_clear_writes[1] == right_clears + 1u);
    now_ms = 1026u;
    assert(hal_keypad_poll() == 0);
    assert(idle_clear_writes[0] == left_clears + 1u &&
           idle_clear_writes[1] == right_clears + 1u);
    now_ms = 1046u;
    assert(hal_keypad_poll() == 0);
    assert(idle_clear_writes[0] == left_clears + 2u &&
           idle_clear_writes[1] == right_clears + 2u);
    /* One full drain fits per call. The third call must be idle. */
    io_cost_us = 800u;
    mock_irq_flags = 1u << 20;
    unsigned reads = left_count_reads + right_count_reads;
    assert(hal_keypad_poll() == 0);
    assert(hal_keypad_poll() == 0);
    assert(hal_keypad_poll() == 0);
    assert(left_count_reads + right_count_reads == reads + 2u);
    io_cost_us = 0;
    left_online = 0;
    for (int i = 0; i < 2; ++i) {
        mock_irq_flags = 1u << 31;
        right_pending_events = 1;
        assert(hal_keypad_poll() == 1);
    }
    left_online = 1;
    io_cost_us = 1600u;
    mock_irq_flags = 1u << 20;
    reads = left_count_reads + right_count_reads;
    for (int i = 0; i < 10; ++i) assert(hal_keypad_poll() == 0);
    assert(left_count_reads + right_count_reads == reads + 4u);
    io_cost_us = 0;
    now_ms += 20u;
    left_pending_events = 1;
    assert(hal_keypad_poll() == 1);
    puts("M7 partial keypad polling passed");
    return 0;
}
