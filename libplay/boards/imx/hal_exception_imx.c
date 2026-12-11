/* SPDX-License-Identifier: MIT */
/* Writable Cortex-M7 exception vectors for Play RT and Play+. */
#include "play_hal.h"
#include "hal_exception_imx.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for the i.MX vector backend"
#endif

#define VECTOR_COUNT 256u
#define VTOR (*(volatile uint32_t *)(uintptr_t)0xe000ed08u)
#define ICSR (*(volatile uint32_t *)(uintptr_t)0xe000ed04u)

extern void Default_Handler(void);
static uint32_t vectors[VECTOR_COUNT] __attribute__((aligned(1024)));
static uint8_t initialized;

static uint32_t irq_lock(void)
{
    uint32_t primask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(primask) :: "memory");
    return primask;
}

static void irq_unlock(uint32_t primask)
{
    __asm volatile("msr primask, %0" :: "r"(primask) : "memory");
}

void hal_exception_imx_init(void)
{
    uint32_t primask = irq_lock();
    if (!initialized) {
        const volatile uint32_t *source =
            (const volatile uint32_t *)(uintptr_t)VTOR;
        for (unsigned i = 0u; i < VECTOR_COUNT; i++) vectors[i] = source[i];
        __asm volatile("dsb" ::: "memory");
        VTOR = (uint32_t)(uintptr_t)vectors;
        __asm volatile("dsb\n isb" ::: "memory");
        initialized = 1u;
    }
    irq_unlock(primask);
}

static int exception_index_ok(unsigned n)
{
    return n >= 2u && n <= 15u &&
           !(n >= 7u && n <= 10u) && n != 13u;
}

int hal_set_exception_handler(hal_exception exc, void (*handler)(void))
{
    unsigned n = (unsigned)exc;
    if (!exception_index_ok(n)) return -1;
    hal_exception_imx_init();
    if (!handler) handler = Default_Handler;
    vectors[n] = (uint32_t)(uintptr_t)handler;
    __asm volatile("dsb\n isb" ::: "memory");
    return 0;
}

void (*hal_get_exception_handler(hal_exception exc))(void)
{
    unsigned n = (unsigned)exc;
    if (!exception_index_ok(n)) return 0;
    hal_exception_imx_init();
    return (void (*)(void))(uintptr_t)vectors[n];
}

int hal_irq_imx_set_handler(unsigned irq, void (*handler)(void))
{
    if (irq >= VECTOR_COUNT - 16u) return -1;
    hal_exception_imx_init();
    if (!handler) handler = Default_Handler;
    vectors[16u + irq] = (uint32_t)(uintptr_t)handler;
    __asm volatile("dsb\n isb" ::: "memory");
    return 0;
}

void hal_pendsv_request(void)
{
    ICSR = 1u << 28;
}
