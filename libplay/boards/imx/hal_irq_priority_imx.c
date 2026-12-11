/* SPDX-License-Identifier: MIT */
/* NVIC priority mapping for the RT1062 Play boards. */
#include "play_hal.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for the i.MX IRQ backend"
#endif

#define NVIC_IP ((volatile uint8_t *)(uintptr_t)0xe000e400u)
#define SHPR3 (*(volatile uint32_t *)(uintptr_t)0xe000ed20u)

static const hal_irq_prio_entry_t table[HAL_IRQ_PRIO_COUNT] = {
    { "systick", -1, 0x80, 0x20 },
    { "pendsv", -2, 0x80, 0xf0 },
    { "dma_audio", 0, 0x80, 0x60 },
    { "lpuart4", 23, 0x80, 0x40 },
    { "usb_otg1", 113, 0x80, 0x70 },
    { "gpio1", 80, 0x80, 0x80 },
    { "pit", 122, 0x80, 0x40 },
    { "dma_led", 5, 0x80, 0x40 },
};

const hal_irq_prio_entry_t *hal_irq_priority_table(void) { return table; }
int hal_irq_priority_count(void) { return HAL_IRQ_PRIO_COUNT; }

int hal_irq_priority_set(hal_irq_prio_id id, uint8_t priority)
{
    if ((unsigned)id >= HAL_IRQ_PRIO_COUNT || (priority & 0x0fu)) return -1;
    if (id == HAL_IRQ_PRIO_SYSTICK) {
        SHPR3 = (SHPR3 & 0x00ffffffu) | ((uint32_t)priority << 24);
    } else if (id == HAL_IRQ_PRIO_PENDSV) {
        SHPR3 = (SHPR3 & 0xff00ffffu) | ((uint32_t)priority << 16);
    } else {
        NVIC_IP[table[id].irq] = priority;
    }
    return 0;
}

int hal_irq_priority_get(hal_irq_prio_id id, uint8_t *priority)
{
    if ((unsigned)id >= HAL_IRQ_PRIO_COUNT || priority == 0) return -1;
    if (id == HAL_IRQ_PRIO_SYSTICK) *priority = (uint8_t)(SHPR3 >> 24);
    else if (id == HAL_IRQ_PRIO_PENDSV) *priority = (uint8_t)(SHPR3 >> 16);
    else *priority = NVIC_IP[table[id].irq];
    return 0;
}

void hal_irq_priority_init(void)
{
    for (unsigned id = 0u; id < HAL_IRQ_PRIO_COUNT; id++)
        (void)hal_irq_priority_set((hal_irq_prio_id)id, table[id].current);
}
