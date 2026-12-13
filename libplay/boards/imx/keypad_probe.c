/* SPDX-License-Identifier: MIT */
/* Emulator probe exercises the production RT/Play+ keypad backend. */
#include "hal_board.h"
#include "hal_cpu.h"
#include "hal_keypad.h"
#include "hal_encoder.h"
#include "play_hal.h"
#include <stdint.h>

static volatile uint32_t *const marker = (volatile uint32_t *)0x20000000u;
static uint32_t milliseconds;

/* The emulator probe has no board clock calibration. */
uint32_t hal_cpu_cycles_per_us(void) { return 600u; }

uint32_t hal_millis(void) { return milliseconds; }
uint64_t hal_micros(void)
{
    static uint64_t us;
    us += 100u;
    return us;
}

void hal_input_push(uint8_t type, uint8_t id, int16_t value)
{
    if (type == HAL_EV_PAD)
        marker[6] = ((uint32_t)id << 8) | (value ? 0x80u : 0u);
}

int main(void)
{
    const hal_board_info_t *board = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = board->id;
    marker[2] = board->app_origin;
    marker[3] = board->ext_ram_base;
    marker[4] = marker[5] = marker[6] = marker[7] = 0u;
    hal_cpu_cycle_counter_start();
    hal_keypad_init();
    hal_keypad_status_t status;
    hal_keypad_get_status(&status);
    marker[4] = status.cfg[0];
    marker[5] = status.cfg[1];
    if (!status.ready) for (;;) { }
    hal_encoder_init();
    for (;;) {
        milliseconds++;
        (void)hal_keypad_poll();
        int delta = hal_encoder_poll();
        if (delta) marker[7] += delta;
    }
}
