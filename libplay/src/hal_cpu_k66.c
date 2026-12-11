/* SPDX-License-Identifier: MIT */
/* MK66 core clock contract, owned by the platform SDK. */
#include "hal_cpu.h"

uint32_t hal_cpu_cycles_per_us(void)
{
    return 180u;
}
