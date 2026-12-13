/* SPDX-License-Identifier: MIT */
/* RT1062 Play-family SAI1 output, PLL_AUDIO and eDMA0 channel 0.
 * Register values follow the stock Play+ clock/pin trace and the RT1062
 * 16-bit stereo framing used by Tracker CE. The self-linked TCD transfers
 * two 512-byte halves and interrupts after each half. */
#include "hal_sai_imx.h"
#include "hal_exception_imx.h"
#include "hal_cache_imx.h"
#include "play_hal.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for this SAI backend"
#endif

#define DMA_BASE 0x400e8000u
#define DMA_TCD_BASE (DMA_BASE + 0x1000u)
#define SAI_BASE 0x40384000u
#define CCM_BASE 0x400fc000u
#define ANALOG_BASE 0x400d8000u
#define IOMUX_BASE 0x401f8000u

typedef struct {
    uint32_t saddr;
    int16_t soff;
    uint16_t attr;
    uint32_t nbytes;
    int32_t slast;
    uint32_t daddr;
    int16_t doff;
    uint16_t citer;
    uint32_t dlast_sga;
    uint16_t csr;
    uint16_t biter;
} audio_tcd_t;
_Static_assert(sizeof(audio_tcd_t) == 32u, "eDMA TCD layout");

static audio_tcd_t ring_tcd
    __attribute__((section(".dma.buffer"), aligned(32)));
static int16_t *ring_buffer;
static uint32_t half_frames;
static hal_sai_imx_refill_fn refill_callback;
static hal_sai_imx_error_fn error_callback;
static void *refill_context;
static volatile hal_sai_imx_status_t status;
static uint8_t initialized;

static volatile uint32_t *r32(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}
static volatile uint8_t *r8(uint32_t address)
{
    return (volatile uint8_t *)(uintptr_t)address;
}

void hal_sai_imx_cache_clean(const void *address, uint32_t bytes)
{
    if (!bytes) return;
    /* The Moth M7 cache policy puts every audio DMA buffer and TCD in this
     * non-cacheable OCRAM window. Cache maintenance on it only lengthens the
     * deadline-critical SAI interrupt. Keep the fallback for other apps. */
    uintptr_t addr = (uintptr_t)address;
    if (hal_cache_imx_dma_window_active &&
        addr >= 0x20200000u && addr < 0x20208000u &&
        bytes <= 0x20208000u - addr)
        return;
    if ((*r32(0xe000ed14u) & (1u << 16)) != 0u) {
        uintptr_t start = (uintptr_t)address & ~(uintptr_t)31u;
        uintptr_t end = ((uintptr_t)address + bytes + 31u) & ~(uintptr_t)31u;
        for (uintptr_t p = start; p < end; p += 32u)
            *r32(0xe000ef68u) = (uint32_t)p; /* DCCMVAC */
    }
    __asm volatile("dsb" ::: "memory");
}

static int init_pll(void)
{
    volatile uint32_t *pll = r32(ANALOG_BASE + 0x70u);
    *pll &= ~(1u << 13);
    *pll = (*pll & ~(3u << 14)) | (1u << 16);
    *r32(ANALOG_BASE + 0x80u) = 15168u;
    *r32(ANALOG_BASE + 0x90u) = 24000u;
    *r32(ANALOG_BASE + 0x170u) &= ~((1u << 15) | (1u << 23));
    *pll = (*pll & ~(0x7fu | (3u << 19) | (1u << 12))) |
           (1u << 13) | 37u | (1u << 19);
    for (uint32_t tries = 0u; tries < 1000000u; ++tries) {
        if (*pll & (1u << 31)) {
            *pll &= ~(1u << 16);
            return 0;
        }
    }
    *pll &= ~(1u << 13);
    return -1;
}

int hal_sai_imx_init(void)
{
    if (initialized) return 0;
    volatile uint32_t *ccgr5 = r32(CCM_BASE + 0x7cu);
    *ccgr5 &= ~(3u << 18);
    if (init_pll() != 0) return -1;
    *r32(CCM_BASE + 0x1cu) =
        (*r32(CCM_BASE + 0x1cu) & ~(3u << 10)) | (2u << 10);
    *r32(CCM_BASE + 0x28u) =
        (*r32(CCM_BASE + 0x28u) & ~(0x3fu | (7u << 6))) |
        9u | (3u << 6);
    *ccgr5 |= 3u << 18;

    /* Both Play M7 stock images use the AD_B1 SAI1 output route. */
    *r32(IOMUX_BASE + 0x120u) = 0x13u;
    *r32(IOMUX_BASE + 0x130u) = 0x13u;
    *r32(IOMUX_BASE + 0x134u) = 0x13u;
    *r32(IOMUX_BASE + 0x138u) = 0x13u;
    *r32(IOMUX_BASE + 0x58cu) = 1u;
    *r32(IOMUX_BASE + 0x5a8u) = 1u;
    *r32(IOMUX_BASE + 0x5acu) = 1u;
    *r32(IOMUX_BASE + 0x310u) = 0x1019u;
    *r32(IOMUX_BASE + 0x320u) = 0x1019u;
    *r32(IOMUX_BASE + 0x324u) = 0x1019u;
    *r32(IOMUX_BASE + 0x328u) = 0x1019u;
    *r32(0x400ac004u) = (*r32(0x400ac004u) & ~7u) | (1u << 19);

    *r32(SAI_BASE + 0x08u) = 1u << 24; /* TX software reset */
    *r32(SAI_BASE + 0x08u) = 0u;
    *r32(SAI_BASE + 0x60u) = 0u;
    *r32(SAI_BASE + 0x0cu) = 16u; /* FIFO watermark */
    *r32(SAI_BASE + 0x10u) = 0x07000003u; /* MCLK1 / 8 bit clock */
    *r32(SAI_BASE + 0x14u) = 1u << 16; /* TX data channel 0 */
    *r32(SAI_BASE + 0x18u) = 0x00010f3bu; /* 2x16-bit I2S, CHMOD */
    *r32(SAI_BASE + 0x1cu) = 0x0f0f0f00u;
    *ccgr5 |= 3u << 6; /* DMA/DMAMUX before stop or programming */
    initialized = 1u;
    return 0;
}

void hal_sai_imx_stop(void)
{
    status.running = 0u;
    *r32(SAI_BASE + 0x08u) = 0u;
    *r8(DMA_BASE + 0x1au) = 0u; /* CERQ channel 0 */
    *r8(DMA_BASE + 0x18u) = 0u; /* CEEI channel 0 */
    *r32(0x400ec000u) = 0u; /* DMAMUX0 channel 0 */
    *r8(DMA_BASE + 0x1fu) = 0u; /* CINT channel 0 */
    *r32(0xe000e180u) = 1u; /* disable DMA0 IRQ */
    *r32(0xe000e180u) = 1u << 16; /* disable shared DMA error IRQ */
    __asm volatile("dsb" ::: "memory");
}

int hal_sai_imx_dma_start(int16_t *ring, uint32_t frames_per_half,
                          hal_sai_imx_refill_fn refill,
                          hal_sai_imx_error_fn error, void *context)
{
    if (!ring || !refill || ((uintptr_t)ring & 31u) != 0u ||
        frames_per_half < 32u || frames_per_half > 256u ||
        (frames_per_half & 7u) != 0u)
        return -1;
    if (status.running) return -2;
    if (hal_sai_imx_init() != 0) return -3;
    hal_sai_imx_stop();
    ring_buffer = ring;
    half_frames = frames_per_half;
    refill_callback = refill;
    error_callback = error;
    refill_context = context;
    status.half_irqs = status.major_irqs = status.errors = status.last_error = 0u;
    *r32(CCM_BASE + 0x7cu) |= 3u << 6; /* DMA/DMAMUX clock */
    *r8(DMA_BASE + 0x1cu) = 0u; /* clear DONE */
    *r8(DMA_BASE + 0x1eu) = 0u; /* clear ERROR */
    *r8(DMA_BASE + 0x1fu) = 0u; /* clear INT */
    *r8(DMA_BASE + 0x19u) = 0u; /* enable error IRQ */

    ring_tcd.saddr = (uint32_t)(uintptr_t)ring;
    ring_tcd.soff = 2;
    ring_tcd.attr = 0x0101u; /* 16-bit source and destination */
    ring_tcd.nbytes = 32u;
    ring_tcd.slast = 0;
    ring_tcd.daddr = SAI_BASE + 0x20u;
    ring_tcd.doff = 0;
    ring_tcd.citer = (uint16_t)(frames_per_half / 4u);
    ring_tcd.dlast_sga = (uint32_t)(uintptr_t)&ring_tcd;
    ring_tcd.csr = 0x16u; /* ESG + half/major interrupts */
    ring_tcd.biter = (uint16_t)(frames_per_half / 4u);
    hal_sai_imx_cache_clean(ring, 8u * frames_per_half);
    hal_sai_imx_cache_clean(&ring_tcd, sizeof ring_tcd);
    const uint32_t *src = (const uint32_t *)(const void *)&ring_tcd;
    volatile uint32_t *dst = r32(DMA_TCD_BASE);
    for (unsigned i = 0u; i < 8u; ++i) dst[i] = src[i];
    *r32(0x400ec000u) = (1u << 31) | 20u; /* SAI1 TX request */
    if (hal_irq_imx_set_handler(0u, hal_sai_imx_dma_irq) != 0 ||
        hal_irq_imx_set_handler(16u, hal_sai_imx_dma_error_irq) != 0)
        return -4;
    *r8(0xe000e400u) = 0x60u;
    *r8(0xe000e410u) = 0x50u;
    *r32(0xe000e100u) = 1u | (1u << 16);
    *r32(SAI_BASE + 0x0cu) = 16u;
    status.running = 1u;
    __asm volatile("dsb" ::: "memory");
    *r8(DMA_BASE + 0x1bu) = 0u; /* SERQ channel 0 */
    *r32(SAI_BASE + 0x08u) = (1u << 31) | (1u << 8) |
                              (1u << 18) | 1u; /* TE, FEF W1C, FRDE */
    return 0;
}

static void stream_error(uint32_t code)
{
    status.errors++;
    status.last_error = code;
    status.total_errors++;
    status.last_error_total = code;
    hal_sai_imx_stop();
    if (error_callback) error_callback(code, refill_context);
}

void hal_sai_imx_dma_irq(void)
{
    if (!(*r32(DMA_BASE + 0x24u) & 1u)) return;
    *r8(DMA_BASE + 0x1fu) = 0u;
    if (!status.running) return;
    if (*r32(DMA_BASE + 0x2cu) & 1u) {
        stream_error(1u); /* eDMA channel error */
        *r8(DMA_BASE + 0x1eu) = 0u;
        return;
    }
    if (*r32(SAI_BASE + 0x08u) & (1u << 18)) {
        stream_error(3u); /* TX FIFO underrun */
        return;
    }
    uintptr_t source = *r32(DMA_TCD_BASE);
    uintptr_t begin = (uintptr_t)ring_buffer;
    uintptr_t middle = begin + 4u * half_frames;
    uintptr_t end = middle + 4u * half_frames;
    if (source == end) source = begin; /* major IRQ before ESG reload */
    if (source < begin || source >= end) {
        stream_error(2u); /* corrupted ring source address */
        return;
    }
    int16_t *half = source < middle ? ring_buffer + 2u * half_frames
                                    : ring_buffer;
    if (source < middle) status.major_irqs++;
    else status.half_irqs++;
    refill_callback(half, half_frames, refill_context);
    hal_sai_imx_cache_clean(half, 4u * half_frames);
    /* Channel 0 was acknowledged on entry. Either boundary reasserts
     * INT, even when the reader has wrapped back into the original half.
     * Leave it pending for the next refill. Count once per late render. */
    if (*r32(DMA_BASE + 0x24u) & 1u)
        status.total_late_refills++;
}

void hal_sai_imx_dma_error_irq(void)
{
    if (!(*r32(DMA_BASE + 0x2cu) & 1u)) return;
    if (status.running) stream_error(1u);
    *r8(DMA_BASE + 0x1eu) = 0u;
}

void hal_sai_imx_snapshot(hal_sai_imx_status_t *out)
{
    if (!out) return;
    out->running = status.running;
    out->half_irqs = status.half_irqs;
    out->major_irqs = status.major_irqs;
    out->errors = status.errors;
    out->last_error = status.last_error;
    out->total_errors = status.total_errors;
    out->total_late_refills = status.total_late_refills;
    out->last_error_total = status.last_error_total;
}
