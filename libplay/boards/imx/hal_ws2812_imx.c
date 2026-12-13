/* SPDX-License-Identifier: MIT */
/* Shared Play RT/Play+ LPSPI4 LED sender. The channel format and peripheral
 * setup follow stock firmware traces. Physical color order is unverified. */
#include "play_hal.h"
#include "hal_led_frame_imx.h"
#include "hal_led_imx.h"
#include "hal_cache_imx.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for the i.MX LED sender"
#endif

#define CCM_BASE 0x400fc000u
#define ANALOG_BASE 0x400d8000u
#define DMA_BASE 0x400e8000u
#define DMAMUX_BASE 0x400ec000u
#define LPSPI4_BASE 0x403a0000u
#define LED_DMA_CHANNEL 5u
#define LED_TCD (DMA_BASE + 0x1000u + LED_DMA_CHANNEL * 0x20u)

static uint8_t wire[HAL_LED_IMX_FRAME_BYTES]
    __attribute__((section(".dma.buffer.led"), aligned(32)));
static uint8_t channels[HAL_LED_IMX_ENTRIES * 3u];
static uint8_t solid[HAL_LED_IMX_ENTRIES * 3u];
static uint8_t ready;
static uint8_t active;
static uint32_t status = 1u;
static uint32_t frames_started, frames_completed, busy_polls;

static volatile uint32_t *reg32(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}

static volatile uint16_t *reg16(uint32_t address)
{
    return (volatile uint16_t *)(uintptr_t)address;
}

static volatile uint8_t *reg8(uint32_t address)
{
    return (volatile uint8_t *)(uintptr_t)address;
}

static int pll2_pfd2_ready(void)
{
    uint32_t pll = *reg32(ANALOG_BASE + 0x30u);
    uint32_t pfd = *reg32(ANALOG_BASE + 0x100u);
    return (pll & 0x80002001u) == 0x80002001u &&
           (pll & 0x00011000u) == 0u &&
           (pfd & 0x00ff0000u) == ((33u << 16) | 0x00400000u);
}

static void clean_dcache(void)
{
    uintptr_t addr = (uintptr_t)wire;
    if (hal_cache_imx_dma_window_active &&
        addr >= 0x20200000u && addr < 0x20208000u &&
        HAL_LED_IMX_FRAME_BYTES <= 0x20208000u - addr)
        return;
    if ((*reg32(0xe000ed14u) & (1u << 16)) == 0u) return;
    for (uint32_t offset = 0u; offset < HAL_LED_IMX_FRAME_BYTES;
         offset += 32u) {
        *reg32(0xe000ef68u) = (uint32_t)(uintptr_t)(wire + offset);
    }
    __asm volatile("dsb" ::: "memory");
}

uint32_t hal_led_imx_status(void)
{
    return status;
}

void hal_led_imx_snapshot(hal_led_imx_snapshot_t *out)
{
    if (!out) return;
    out->status = status;
    out->active = active;
    out->frames_started = frames_started;
    out->frames_completed = frames_completed;
    out->busy_polls = busy_polls;
}

#if defined(LIBPLAY_BOOT_PAD_MARKER)
void hal_led_imx_diag_rearm(void)
{
    *reg32(LPSPI4_BASE + 0x1cu) = 0u;
    *reg8(DMA_BASE + 0x1au) = LED_DMA_CHANNEL;
    *reg32(DMAMUX_BASE + 4u * LED_DMA_CHANNEL) = 0u;
    *reg32(LPSPI4_BASE + 0x10u) = 0u;
    ready = 0u;
    active = 0u;
    status = 1u;
    hal_ws2812_init();
}
#endif

void hal_ws2812_init(void)
{
    if (ready) return;
    if (!pll2_pfd2_ready()) { status = 1u; return; }

    /* 528 MHz PLL2 PFD2 / 5 = 57.6 MHz LPSPI source. Close LPSPI4's
     * gate before changing the root, even if a loader left it enabled. */
    *reg32(CCM_BASE + 0x6cu) &= ~(3u << 6);
    uint32_t cbcmr = *reg32(CCM_BASE + 0x18u);
    *reg32(CCM_BASE + 0x18u) = (cbcmr & ~0x1c000030u) |
                                (4u << 26) | (3u << 4);
    *reg32(CCM_BASE + 0x6cu) |= (3u << 6) | (3u << 26);
    *reg32(CCM_BASE + 0x7cu) |= 3u << 6;

    *reg32(0x401f8190u) = 1u; /* GPIO_B1_05 LPSPI4 SDI */
    *reg32(0x401f8194u) = 1u; /* GPIO_B1_06 LPSPI4 SDO */
    *reg32(0x401f8198u) = 1u; /* GPIO_B1_07 LPSPI4 SCK */
    *reg32(0x401f8524u) = 1u;
    *reg32(0x401f8528u) = 1u;
    *reg32(0x401f8520u) = 1u;
    *reg32(0x401f8380u) = 0x1099u;
    *reg32(0x401f8384u) = 0x1099u;
    *reg32(0x401f8388u) = 0x1099u;

    *reg32(LPSPI4_BASE + 0x10u) = 0u;
    *reg32(LPSPI4_BASE + 0x10u) = 0x302u; /* reset, clear TX/RX FIFOs */
    *reg32(LPSPI4_BASE + 0x10u) = 0u;
    *reg32(LPSPI4_BASE + 0x24u) = 1u;     /* master */
    *reg32(LPSPI4_BASE + 0x40u) = 0x39393806u;
    *reg32(LPSPI4_BASE + 0x58u) = 0u;
    *reg32(LPSPI4_BASE + 0x60u) = 0x880007u; /* LSB first, RX masked, 8 bit */
    *reg32(LPSPI4_BASE + 0x1cu) = 0u;
    *reg32(LPSPI4_BASE + 0x10u) = 1u;
    *reg8(DMA_BASE + 0x1au) = LED_DMA_CHANNEL;
    *reg32(DMAMUX_BASE + 4u * LED_DMA_CHANNEL) = 0u;
    ready = 1u;
    active = 0u;
    status = 0u;
}

int hal_ws2812_busy(void)
{
    if (!active) return 0;
    if (*reg32(DMA_BASE + 0x2cu) & (1u << LED_DMA_CHANNEL)) {
        status = 2u;
    }
    if (status == 0u &&
        (*reg16(LED_TCD + 0x1cu) & 0x80u) == 0u) {
        busy_polls++;
        return 1;
    }
    if (status == 0u &&
        ((*reg32(LPSPI4_BASE + 0x5cu) & 0x1fu) != 0u ||
         (*reg32(LPSPI4_BASE + 0x14u) & 0x1000000u) != 0u)) {
        busy_polls++;
        return 1;
    }
    if (status == 0u) frames_completed++;
    *reg32(LPSPI4_BASE + 0x1cu) = 0u;
    *reg8(DMA_BASE + 0x1au) = LED_DMA_CHANNEL;
    *reg32(DMAMUX_BASE + 4u * LED_DMA_CHANNEL) = 0u;
    active = 0u;
    return 0;
}

void hal_ws2812_frame(const uint8_t *rgb, int n)
{
    if (!ready || status != 0u || rgb == NULL || n <= 0 ||
        hal_ws2812_busy()) return;
    if (n > (int)HAL_LED_IMX_ENTRIES) n = HAL_LED_IMX_ENTRIES;
    for (unsigned entry = 0u; entry < HAL_LED_IMX_ENTRIES; entry++) {
        uint8_t r = entry < (unsigned)n ? rgb[entry * 3u] : 0u;
        uint8_t g = entry < (unsigned)n ? rgb[entry * 3u + 1u] : 0u;
        uint8_t b = entry < (unsigned)n ? rgb[entry * 3u + 2u] : 0u;
        /* Physical Play+ RGB probe showed the G,B,R ordering below swaps
         * red and blue. Keep RT's provisional order until tested there. */
        channels[entry * 3u] = g;
#if defined(LIBPLAY_BOARD_PLUS)
        channels[entry * 3u + 1u] = r;
        channels[entry * 3u + 2u] = b;
#else
        channels[entry * 3u + 1u] = b;
        channels[entry * 3u + 2u] = r;
#endif
    }
    hal_led_frame_imx_encode(wire, channels);
    clean_dcache();
    __asm volatile("dsb" ::: "memory");

    *reg8(DMA_BASE + 0x1au) = LED_DMA_CHANNEL; /* CERQ */
    *reg8(DMA_BASE + 0x1cu) = LED_DMA_CHANNEL; /* CDNE */
    *reg8(DMA_BASE + 0x1eu) = LED_DMA_CHANNEL; /* CERR */
    *reg32(DMA_BASE) &= ~0xa0u;              /* normal minor loop, not halted */
    *reg32(DMAMUX_BASE + 4u * LED_DMA_CHANNEL) = 0u;
    *reg32(LED_TCD) = (uint32_t)(uintptr_t)wire;
    *reg16(LED_TCD + 0x04u) = 1u;
    *reg16(LED_TCD + 0x06u) = 0u;
    *reg32(LED_TCD + 0x08u) = 1u;
    *reg32(LED_TCD + 0x0cu) = 0u;
    *reg32(LED_TCD + 0x10u) = LPSPI4_BASE + 0x64u;
    *reg16(LED_TCD + 0x14u) = 0u;
    *reg16(LED_TCD + 0x16u) = HAL_LED_IMX_FRAME_BYTES;
    *reg32(LED_TCD + 0x18u) = 0u;
    *reg16(LED_TCD + 0x1cu) = 8u; /* DREQ */
    *reg16(LED_TCD + 0x1eu) = HAL_LED_IMX_FRAME_BYTES;
    *reg32(DMAMUX_BASE + 4u * LED_DMA_CHANNEL) = 0x80000050u;
    *reg32(LPSPI4_BASE + 0x1cu) = 1u; /* TX DMA enable */
    active = 1u;
    frames_started++;
    *reg8(DMA_BASE + 0x1bu) = LED_DMA_CHANNEL; /* SERQ */
}

void hal_ws2812_fill(uint8_t g, uint8_t r, uint8_t b)
{
    for (unsigned entry = 0u; entry < HAL_LED_IMX_ENTRIES; entry++) {
        solid[entry * 3u] = r;
        solid[entry * 3u + 1u] = g;
        solid[entry * 3u + 2u] = b;
    }
    hal_ws2812_frame(solid, HAL_LED_IMX_ENTRIES);
}

void hal_ws2812_marker(uint8_t g, uint8_t r, uint8_t b)
{
    for (unsigned i = 0u; i < sizeof solid; i++) solid[i] = 0u;
    solid[0] = r;
    solid[1] = g;
    solid[2] = b;
    hal_ws2812_frame(solid, HAL_LED_IMX_ENTRIES);
}
