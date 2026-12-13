/* SPDX-License-Identifier: MIT */
/* Play RT / Play+ keypad wakeup. Stock uses GPIO2's high-half IRQ to mark
 * both TCA8418 instances for a later foreground FIFO drain. Its board setup
 * enables falling edges on GPIO2_IO20/30/31; the handler need not guess
 * which of these lines belongs to which keypad. */
#include "hal_exception_imx.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select a Play i.MX board for the keypad IRQ backend"
#endif

#define GPIO2_BASE 0x401bc000u
#define GPIO2_GDIR 0x04u
#define GPIO2_ICR2 0x10u
#define GPIO2_IMR 0x14u
#define GPIO2_ISR 0x18u
#define GPIO2_EDGE_SEL 0x1cu
#define KEYPAD_IRQ 83u
#define KEYPAD_MASK ((1u << 20) | (1u << 30) | (1u << 31))
#define ICR2_MASK ((3u << 8) | (3u << 28) | (3u << 30))

static volatile uint32_t pending;
static volatile uint32_t irq_count;

static volatile uint32_t *gpio(uint32_t offset)
{
    return (volatile uint32_t *)(uintptr_t)(GPIO2_BASE + offset);
}

static void keypad_gpio2_irq(void)
{
    uint32_t active = *gpio(GPIO2_ISR) & *gpio(GPIO2_IMR) & 0xffff0000u;
    *gpio(GPIO2_ISR) = active; /* W1C all active high-half sources. */
    active &= KEYPAD_MASK;
    if (active) {
        __atomic_fetch_or(&pending, active, __ATOMIC_RELAXED);
        irq_count++;
    }
}

void hal_keypad_irq_init_imx(void)
{
    *(volatile uint32_t *)(uintptr_t)0x400fc068u |= 3u << 30; /* GPIO2 */
    *(volatile uint32_t *)(uintptr_t)0x400fc078u |= 3u << 2;  /* IOMUXC */
    /* GPIO_B1_04/14/15 are the three stock high-half interrupt inputs.
     * The stock board setup leaves their pad-control values inherited. */
    *(volatile uint32_t *)(uintptr_t)0x401f818cu = 5u;
    *(volatile uint32_t *)(uintptr_t)0x401f81b4u = 5u;
    *(volatile uint32_t *)(uintptr_t)0x401f81b8u = 5u;
    *gpio(GPIO2_GDIR) &= ~KEYPAD_MASK;
    *gpio(GPIO2_IMR) &= 0x0000ffffu;
    *gpio(GPIO2_EDGE_SEL) &= ~KEYPAD_MASK;
    *gpio(GPIO2_ICR2) = (*gpio(GPIO2_ICR2) & ~ICR2_MASK) | ICR2_MASK;
    *gpio(GPIO2_ISR) = 0xffff0000u;
    pending = irq_count = 0u;
    (void)hal_irq_imx_set_handler(KEYPAD_IRQ, keypad_gpio2_irq);
    ((volatile uint8_t *)(uintptr_t)0xe000e400u)[KEYPAD_IRQ] = 0x90u;
    *(volatile uint32_t *)(uintptr_t)0xe000e288u = 1u << 19;
    *(volatile uint32_t *)(uintptr_t)0xe000e108u = 1u << 19;
    *gpio(GPIO2_IMR) |= KEYPAD_MASK;
}

uint32_t hal_keypad_irq_take_imx(void)
{
    return __atomic_exchange_n(&pending, 0u, __ATOMIC_ACQ_REL);
}

uint32_t hal_keypad_irq_count_imx(void)
{
    return irq_count;
}
