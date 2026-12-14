/* RT1062 Play-family runtime bring-up after startup_app.S has initialized
 * SEMC and copied the application's initialized sections. */
#include "play_hal.h"
#include "hal_debug.h"
#include "hal_exception_imx.h"
#include "hal_i2c.h"
#include "hal_time_imx.h"
#include "hal_boot_pad_marker_imx.h"
#include "hal_power_imx.h"
#include "hal_core_clock_imx.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for the i.MX runtime"
#endif

void hal_init(void)
{
    hal_debug_stage = 0x10u;
    hal_debug_sub = 0u;
    hal_boot_pad_marker_imx(4u);
    hal_power_init_imx();
    /* Run from ITCM after SDRAM and the power latch are ready, before
     * configuring timers, DMA or interrupts. */
    if (hal_time_imx_configured_hz() == 528000000u && imx_try_600mhz())
        hal_time_imx_init_32k();
    else
        hal_time_imx_init();
    hal_boot_pad_marker_imx(5u);
#if defined(LIBPLAY_BOOT_TIME_RATIO_PROBE)
    /* Report observed DWT cycles per GPT tick as 16 pad bits, LSB first.
     * This avoids depending on the possibly incorrect inferred GPT rate. */
    volatile uint32_t *const gpt_count =
        (volatile uint32_t *)(uintptr_t)0x401ec024u;
    volatile uint32_t *const dwt_count =
        (volatile uint32_t *)(uintptr_t)0xe0001004u;
    uint32_t start_ticks = *gpt_count;
    uint32_t start_cycles = *dwt_count;
    for (volatile uint32_t i = 0u; i < 1000000u; ++i) { }
    uint32_t delta_ticks = *gpt_count - start_ticks;
    uint32_t delta_cycles = *dwt_count - start_cycles;
    uint32_t ratio = delta_ticks ? delta_cycles / delta_ticks : 0xffffu;
    hal_boot_pad_bits_imx((uint16_t)(ratio > 0xffffu ? 0xffffu : ratio));
    for (;;) { }
#endif
#if defined(LIBPLAY_BOOT_TIME_CLOCK_PROBE)
    /* RGB bit planes, LSB at the top-left pad: red = GPT prescaler readback,
     * green = DWT/GPT ratio on the existing source, blue = ratio with the
     * independent 32 kHz GPT source and no prescaler. All values are raw. */
    volatile uint32_t *const gpt_cr =
        (volatile uint32_t *)(uintptr_t)0x401ec000u;
    volatile uint32_t *const gpt_pr =
        (volatile uint32_t *)(uintptr_t)0x401ec004u;
    volatile uint32_t *const gpt_sr =
        (volatile uint32_t *)(uintptr_t)0x401ec008u;
    volatile uint32_t *const gpt_ir =
        (volatile uint32_t *)(uintptr_t)0x401ec00cu;
    volatile uint32_t *const gpt_count =
        (volatile uint32_t *)(uintptr_t)0x401ec024u;
    volatile uint32_t *const dwt_count =
        (volatile uint32_t *)(uintptr_t)0xe0001004u;
    uint16_t prescaler = (uint16_t)(*gpt_pr & 0xfffu);
    uint32_t ticks0 = *gpt_count;
    uint32_t cycles0 = *dwt_count;
    for (volatile uint32_t i = 0u; i < 1000000u; ++i) { }
    uint32_t ticks1 = *gpt_count - ticks0;
    uint32_t cycles1 = *dwt_count - cycles0;
    uint32_t ratio1 = ticks1 ? cycles1 / ticks1 : 0xffffu;

    *gpt_cr = 0u;
    *gpt_ir = 0u;
    *gpt_cr = 1u << 15;
    for (uint32_t i = 0u; i < 100000u && (*gpt_cr & (1u << 15)); ++i) { }
    *gpt_sr = 0x3fu;
    *gpt_pr = 0u;
    *gpt_cr = (4u << 6) | (1u << 9) | (1u << 1) | 1u;
    ticks0 = *gpt_count;
    cycles0 = *dwt_count;
    for (volatile uint32_t i = 0u; i < 1000000u; ++i) { }
    ticks1 = *gpt_count - ticks0;
    cycles1 = *dwt_count - cycles0;
    uint32_t ratio32k = ticks1 ? cycles1 / ticks1 : 0xffffu;
    hal_boot_pad_rgb_bits_imx(prescaler,
        (uint16_t)(ratio1 > 0xffffu ? 0xffffu : ratio1),
        (uint16_t)(ratio32k > 0xffffu ? 0xffffu : ratio32k));
    for (;;) { }
#endif
#if defined(LIBPLAY_BOOT_TIME_SOURCE_PROBE)
    /* Diagnostic only: inspect the oscillator setup, then try ipg_clk. */
    volatile uint32_t *const ccgr1 =
        (volatile uint32_t *)(uintptr_t)0x400fc06cu;
    volatile uint32_t *const gpt_cr =
        (volatile uint32_t *)(uintptr_t)0x401ec000u;
    volatile uint32_t *const gpt_pr =
        (volatile uint32_t *)(uintptr_t)0x401ec004u;
    volatile uint32_t *const gpt_sr =
        (volatile uint32_t *)(uintptr_t)0x401ec008u;
    volatile uint32_t *const gpt_ir =
        (volatile uint32_t *)(uintptr_t)0x401ec00cu;
    volatile uint32_t *const gpt_count =
        (volatile uint32_t *)(uintptr_t)0x401ec024u;
    uint32_t code;
    if ((*ccgr1 & 0x00f00000u) != 0x00f00000u) {
        code = 14u;
    } else if ((*gpt_cr & 0x00008743u) != 0x00000743u) {
        code = 15u;
    } else {
        *gpt_cr = 0u;
        *gpt_ir = 0u;
        *gpt_cr = 0x00008000u;
        for (uint32_t i = 0u; i < 100000u && (*gpt_cr & 0x8000u); ++i) { }
        *gpt_sr = 0x3fu;
        *gpt_pr = 0u;
        *gpt_cr = 0x00000243u; /* ipg_clk, free-run, ENMOD, enable */
        uint32_t before = *gpt_count;
        for (volatile uint32_t i = 0u; i < 1000000u; ++i) { }
        code = *gpt_count == before ? 13u : 12u;
    }
    hal_boot_pad_marker_imx(code);
    for (;;) { }
#endif
#if defined(LIBPLAY_BOOT_TIME_COUNTER_PROBE)
    /* Report counter motion without entering the longer calibration path.
     * 12 pads: both move; 13: GPT1 stopped; 14: DWT stopped; 15: both. */
    volatile uint32_t *const gpt_count =
        (volatile uint32_t *)(uintptr_t)0x401ec024u;
    volatile uint32_t *const dwt_count =
        (volatile uint32_t *)(uintptr_t)0xe0001004u;
    uint32_t gpt_start = *gpt_count;
    uint32_t dwt_start = *dwt_count;
    for (volatile uint32_t i = 0u; i < 1000000u; ++i) { }
    uint32_t code = 12u + (*gpt_count == gpt_start) +
                    2u * (*dwt_count == dwt_start);
    hal_boot_pad_marker_imx(code);
    for (;;) { }
#endif
#if defined(LIBPLAY_BOOT_TIME_GPT_GUARD)
    /* Diagnostic: detect a stopped GPT before the 10 ms calibration wait. */
    volatile uint32_t *const gpt_count =
        (volatile uint32_t *)(uintptr_t)0x401ec024u;
    uint32_t gpt_start = *gpt_count;
    for (volatile uint32_t i = 0u; i < 1000000u; ++i) { }
    if (*gpt_count == gpt_start) {
        hal_boot_pad_marker_imx(13u);
        for (;;) { }
    }
#endif
    if (hal_time_imx_calibrate_cycles_per_us() == 0u) {
        hal_debug_stage = 0xe6u;
        uint32_t reason = hal_time_imx_calibration_error();
        hal_boot_pad_marker_imx(reason == 2u ? 12u :
                                reason == 3u ? 14u :
                                reason == 4u ? 15u : 16u);
        for (;;) { }
    }
    hal_boot_pad_marker_imx(6u);
    hal_exception_imx_init();
    hal_irq_priority_init();
    hal_boot_pad_marker_imx(7u);

    hal_debug_stage = 0x11u;
    hal_usb_init();
    hal_boot_pad_marker_imx(8u);
    hal_debug_stage = 0x12u;

    hal_i2c_init();
    hal_debug_stage = 0x19u;
    hal_input_init();
    hal_boot_pad_marker_imx(9u);
    hal_debug_stage = 0x1au;
    hal_systick_init();
    hal_boot_pad_marker_imx(10u);
    hal_debug_stage = 0x1cu;
}
