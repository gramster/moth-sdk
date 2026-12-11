/* SPDX-License-Identifier: MIT */
/* Exercise writable M7 vectors and SDK PendSV priority/request APIs. */
#include "hal_board.h"
#include "play_hal.h"

static void control_handler(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    marker[4] = 0x50454e44u; /* PEND */
}

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *info = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = info->id;
    marker[2] = info->app_origin;
    marker[3] = info->ext_ram_base;
    marker[4] = 0u;
    if (hal_set_exception_handler(HAL_EXC_PENDSV, control_handler) != 0 ||
        hal_get_exception_handler(HAL_EXC_PENDSV) != control_handler ||
        hal_set_exception_handler((hal_exception)1, control_handler) == 0 ||
        hal_irq_priority_set(HAL_IRQ_PRIO_PENDSV, 0xf0u) != 0) {
        marker[4] = 0x45525221u; /* ERR! */
        for (;;) { }
    }
    uint8_t priority = 0u;
    if (hal_irq_priority_get(HAL_IRQ_PRIO_PENDSV, &priority) != 0 ||
        priority != 0xf0u) {
        marker[4] = 0x50524921u; /* PRI! */
        for (;;) { }
    }
    __asm volatile("cpsie i" ::: "memory");
    hal_pendsv_request();
    for (;;) { }
}
