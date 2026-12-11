/* SPDX-License-Identifier: MIT */
/* Emulator probe for the RT/Play+ reference clock and DWT calibration. */
#include "hal_board.h"
#include "hal_cpu.h"
#include "hal_time_imx.h"
#include "hal_timer.h"
#include "play_hal.h"
#include <stdint.h>

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *info = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = info->id;
    marker[2] = info->app_origin;
    marker[3] = info->ext_ram_base;
    hal_time_imx_init();
    uint64_t before = hal_micros();
    uint32_t rate = hal_time_imx_calibrate_cycles_per_us();
    uint64_t after = hal_micros();
    uint32_t millis = hal_millis();
    volatile uint32_t *cycles = (volatile uint32_t *)0xe0001004u;
    *cycles = 0u;
    uint32_t reset_cycles = *cycles;
    hal_deadline_t deadline;
    hal_deadline_start(&deadline, 1000u);
    while (!hal_deadline_expired(&deadline)) { }
    uint32_t elapsed = hal_deadline_elapsed_us(&deadline);
    *cycles = 0xffff0000u;
    hal_deadline_start(&deadline, 200u);
    while (!hal_deadline_expired(&deadline)) { }
    uint32_t wrap_elapsed = hal_deadline_elapsed_us(&deadline);
    marker[5] = rate;
    marker[6] = (uint32_t)before;
    marker[7] = (uint32_t)after;
    marker[8] = millis;
    marker[9] = reset_cycles;
    marker[4] = rate >= 594u && rate <= 606u &&
                after >= before + 10000u &&
                millis >= 10u &&
                hal_time_imx_cycles_per_us() == rate &&
                hal_cpu_cycles_per_us() == rate &&
                reset_cycles < 60000u &&
                elapsed >= 1000u && elapsed <= 5000u &&
                wrap_elapsed >= 200u && wrap_elapsed <= 5000u ? 600u : 0u;
    for (;;) { }
}
