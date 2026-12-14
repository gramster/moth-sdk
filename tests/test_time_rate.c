/* SPDX-License-Identifier: MIT */
#include "../libplay/boards/imx/hal_time_rate.h"
#include <assert.h>

int main(void)
{
    assert(hal_time_select_hz(32768, 465000000, 528000000) == 528000000);
    assert(hal_time_select_hz(32768, 489000000, 528000000) == 528000000);
    assert(hal_time_select_hz(32768, 550000000, 528000000) == 528000000);
    assert(hal_time_select_hz(32768, 465123456, 0) == 465123456);
    assert(hal_time_select_hz(32768, 465123456, 720000000) == 465123456);
    assert(hal_time_select_hz(32768, 465123456, 240000000) == 465123456);
    assert(hal_time_select_hz(24000000, 601123456, 528000000) == 601123456);
    assert(hal_time_select_hz(1000000, 490123456, 528000000) == 490123456);
    assert(hal_time_select_hz(32768, 556000000, 600000000) == 600000000);
    assert(hal_time_select_hz(32768, 1250000000, 600000000) == 1250000000);
    return 0;
}
