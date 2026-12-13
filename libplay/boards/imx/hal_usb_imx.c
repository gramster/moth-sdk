/* SPDX-License-Identifier: MIT */
/* USB1 device controller and class-compliant USB-MIDI for Play RT/Play+.
 * The endpoint schedule is in OCRAM and all DMA accesses are cache managed.
 * Service is polled so application IRQ policy does not affect enumeration. */
#include "play_hal.h"
#include "hal_usb_midi.h"
#include "hal_timer.h"
#include "hal_cache_imx.h"
#include <string.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for the i.MX USB backend"
#endif

#define USB 0x402e0000u
#define USBCMD 0x140u
#define USBSTS 0x144u
#define USBINTR 0x148u
#define DEVICEADDR 0x154u
#define ENDPTLISTADDR 0x158u
#define USBMODE 0x1a8u
#define EPSETUPSR 0x1acu
#define EPPRIME 0x1b0u
#define EPCOMPLETE 0x1bcu
#define ENDPTCTRL0 0x1c0u
#define ENDPTCTRL1 0x1c4u
#define EP0_OUT 1u
#define EP0_IN (1u << 16)
#define EP1_OUT 2u
#define EP1_IN (1u << 17)
#define QH(ep, dir) (((ep) * 2u) + (dir))
#define TX_RING 128u
#define RX_QUEUE 16u

static uint32_t qh[16][16]
    __attribute__((section(".dma.buffer.usb"), aligned(2048)));
static uint32_t dtd[4][8]
    __attribute__((section(".dma.buffer.usb"), aligned(32)));
static uint8_t ep0_tx[64] __attribute__((section(".dma.buffer.usb"), aligned(32)));
static uint8_t ep0_rx[64] __attribute__((section(".dma.buffer.usb"), aligned(32)));
static uint8_t midi_rx[64] __attribute__((section(".dma.buffer.usb"), aligned(32)));
static uint8_t midi_tx[64] __attribute__((section(".dma.buffer.usb"), aligned(32)));
static uint8_t tx_ring[TX_RING * 4u];
static uint16_t tx_head, tx_tail;
static uint8_t rx_head, rx_tail, tx_busy, rx_busy, configured;
static uint8_t ep0_pending, pending_address, pending_config;
static const uint8_t *ep0_data;
static uint16_t ep0_remaining;
static uint32_t clock_count, last_clock_us;
static midi_parser_t parser;
static hal_usb_midi_stats_t stats;
typedef struct { midi_msg_t msg; uint8_t sysex[MIDI_SYSEX_MAX]; } queued_msg_t;
static queued_msg_t rx_queue[RX_QUEUE];

static volatile uint32_t *reg(uint32_t base, uint32_t offset)
{ return (volatile uint32_t *)(uintptr_t)(base + offset); }

static uint32_t irq_lock(void)
{
    uint32_t state;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(state) :: "memory");
    return state;
}

static void irq_unlock(uint32_t state)
{ __asm volatile("msr primask, %0" :: "r"(state) : "memory"); }

static void cache_range(void *data, uint32_t bytes, int invalidate)
{
    uintptr_t addr = (uintptr_t)data;
    if (hal_cache_imx_dma_window_active &&
        addr >= 0x20200000u && addr < 0x20208000u &&
        bytes <= 0x20208000u - addr)
        return;
    if (!(*reg(0xe000ed00u, 0x14u) & (1u << 16))) return;
    uintptr_t start = (uintptr_t)data & ~(uintptr_t)31u;
    uintptr_t end = ((uintptr_t)data + bytes + 31u) & ~(uintptr_t)31u;
    for (uintptr_t p = start; p < end; p += 32u)
        *reg(0xe000ef00u, invalidate ? 0x5cu : 0x68u) = (uint32_t)p;
    __asm volatile("dsb" ::: "memory");
}

static const uint8_t device_descriptor[18] = {
    18, 1, 0, 2, 0, 0, 0, 64, 0x09, 0x12, 0x02, 0x00,
    0, 1, 1, 2, 0, 1
};
static const uint8_t config_descriptor[83] = {
    9,2,83,0,1,1,0,0x80,50,
    9,4,0,0,2,1,3,0,0,
    7,0x24,1,1,0,0x25,0,
    6,0x24,2,1,1,0,
    6,0x24,2,2,2,0,
    9,0x24,3,1,3,1,2,1,0,
    9,0x24,3,2,4,1,1,1,0,
    9,5,1,2,64,0,0,0,0,
    5,0x25,1,1,1,
    9,5,0x81,2,64,0,0,0,0,
    5,0x25,1,1,3
};
static const uint8_t lang_descriptor[] = {4,3,9,4};
static const uint8_t qualifier_descriptor[] = {10,6,0,2,0,0,0,64,1,0};
static const uint8_t manufacturer_descriptor[] = {
    16,3,'L',0,'i',0,'b',0,'P',0,'l',0,'a',0,'y',0
};
static const uint8_t product_descriptor[] = {
    24,3,'P',0,'l',0,'a',0,'y',0,' ',0,'U',0,'S',0,'B',0,' ',0,'M',0,'I',0
};

static void schedule(unsigned ep, unsigned dir, unsigned slot,
                     void *buffer, uint16_t len)
{
    uint32_t *t = dtd[slot];
    uint32_t *h = qh[QH(ep, dir)];
    uintptr_t b = (uintptr_t)buffer;
    memset(t, 0, 32);
    t[0] = 1u; /* terminate */
    t[1] = ((uint32_t)len << 16) | (1u << 15) | (1u << 7);
    for (unsigned i = 0; i < 5; ++i) t[2 + i] = (uint32_t)((b & ~(uintptr_t)4095u) + i * 4096u);
    t[2] = (uint32_t)b;
    h[2] = (uint32_t)(uintptr_t)t;
    h[3] = 0u;
    if (dir && len) cache_range(buffer, len, 0);
    if (!dir && len) cache_range(buffer, len, 1);
    cache_range(t, 32, 0);
    cache_range(h, 64, 0);
    *reg(USB, EPPRIME) = 1u << (ep + dir * 16u);
}

static void reset_schedule(int bus_reset)
{
#ifdef LIBPLAY_USB_PROBE_DELAY
    /* Simulate a long audio preemption before touching EP0's setup buffer. */
    if (bus_reset) {
        uint32_t start = hal_micros();
        while ((uint32_t)(hal_micros() - start) < 3000u) { }
    }
#endif
    if (bus_reset) {
        /* EP0 OUT remains live. The host may already have written SETUP
         * at bytes 40..47 while foreground polling was preempted. Keep
         * that DMA-owned cache line intact until handle_setup reads it. */
        memset(qh[0], 0, 32u);
        memset(qh + 1, 0, sizeof qh - sizeof qh[0]);
    } else {
        memset(qh, 0, sizeof qh);
    }
    memset(dtd, 0, sizeof dtd);
    for (unsigned i = 0; i < 16u; i++) {
        qh[i][0] = 64u << 16;
        if (i < 2u) qh[i][0] |= 1u << 15; /* setup interrupt */
        qh[i][2] = 1u;
    }
    cache_range(qh[0], 32u, 0);
    cache_range(qh + 1, sizeof qh - sizeof qh[0], 0);
    if (!bus_reset) cache_range(qh[0] + 8, 32u, 0);
    *reg(USB, ENDPTLISTADDR) = (uint32_t)(uintptr_t)qh;
    *reg(USB, ENDPTCTRL0) = (1u << 23) | (1u << 7);
    *reg(USB, ENDPTCTRL1) = (1u << 23) | (2u << 18) |
                           (1u << 7) | (2u << 2);
    *reg(USB, DEVICEADDR) = 0u;
    configured = tx_busy = rx_busy = ep0_pending = 0u;
    ep0_data = 0;
    ep0_remaining = 0u;
    tx_head = tx_tail = rx_head = rx_tail = 0u;
    midi_parser_init(&parser);
}

void hal_usb_midi_reset(void)
{
    tx_head = tx_tail = rx_head = rx_tail = 0u;
    tx_busy = rx_busy = 0u;
    clock_count = last_clock_us = 0u;
    memset(&stats, 0, sizeof stats);
    midi_parser_init(&parser);
}

void hal_usb_midi_init(void) { hal_usb_midi_reset(); }

void hal_usb_init(void)
{
    hal_usb_midi_init();
    /* PLL_USB1 and PHY1 sequence follows the RT SDK USBHS0 clock setup. */
    volatile uint32_t *pll = reg(0x400d8000u, 0x10u);
    if (!(*pll & (1u << 13))) {
        *pll = (*pll & ~(3u << 14)) | (1u << 16);
        *pll = (*pll & ~1u) | (1u << 13) | (1u << 12) | (1u << 6);
        for (uint32_t i = 0u; i < 100000u && !(*pll & (1u << 31)); i++) { }
        *pll &= ~(1u << 16);
    } else *pll |= 1u << 6;
    *reg(0x400d9000u, 0x30u) &= ~((1u << 31) | (1u << 30));
    *reg(0x400d9000u, 0x00u) = 0u;
    *reg(0x400d9000u, 0x30u) |= (1u << 20) | (1u << 19) |
                                     (1u << 15) | (1u << 14);
    *reg(0x400fc000u, 0x80u) |= 3u; /* CCM CCGR6 CG0 */
    *reg(USB, USBCMD) = 2u;
    for (uint32_t i = 0u; i < 100000u && (*reg(USB, USBCMD) & 2u); i++) { }
    *reg(USB, USBMODE) = 2u;
    reset_schedule(0);
    *reg(USB, USBSTS) = 0xffffffffu;
    *reg(USB, EPCOMPLETE) = 0xffffffffu;
    *reg(USB, USBINTR) = 0u; /* serviced by hal_usb_poll */
    *reg(USB, USBCMD) = 1u;
}

static void receive_midi(uint16_t bytes)
{
    stats.rx_bytes += bytes;
    stats.rx_packets += bytes / 4u;
    for (unsigned i = 0; i + 3u < bytes; i += 4u) {
        midi_msg_t msg;
        int result = midi_usb_decode(&parser, 0u, midi_rx + i, &msg);
        if (result < 0) { stats.rx_malformed++; continue; }
        if (result == 0) continue;
        if (msg.type == MIDI_MSG_CLOCK) {
            clock_count++;
            last_clock_us = (uint32_t)hal_micros();
        }
        uint8_t next = (uint8_t)((rx_head + 1u) & (RX_QUEUE - 1u));
        if (next == rx_tail) { stats.rx_dropped++; continue; }
        rx_queue[rx_head].msg = msg;
        if (msg.type == MIDI_MSG_SYSEX) {
            memcpy(rx_queue[rx_head].sysex, msg.sysex, msg.sysex_len);
            rx_queue[rx_head].msg.sysex = rx_queue[rx_head].sysex;
        }
        rx_head = next;
        stats.rx_messages++;
    }
}

static void handle_setup(void)
{
    uint8_t setup[8];
    cache_range(qh[0], 64u, 1);
    memcpy(setup, (uint8_t *)qh[0] + 40u, sizeof setup);
    *reg(USB, EPSETUPSR) = EP0_OUT;
    uint16_t value = (uint16_t)(setup[2] | ((uint16_t)setup[3] << 8));
    uint16_t length = (uint16_t)(setup[6] | ((uint16_t)setup[7] << 8));
    const uint8_t *descriptor = 0;
    uint16_t size = 0;
    pending_address = pending_config = 0u;
    ep0_data = 0;
    ep0_remaining = 0u;
    if (setup[0] == 0x80u && setup[1] == 6u) {
        switch (value) {
        case 0x0100: descriptor = device_descriptor; size = sizeof device_descriptor; break;
        case 0x0200: descriptor = config_descriptor; size = sizeof config_descriptor; break;
        case 0x0600: descriptor = qualifier_descriptor; size = sizeof qualifier_descriptor; break;
        case 0x0300: descriptor = lang_descriptor; size = sizeof lang_descriptor; break;
        case 0x0301: descriptor = manufacturer_descriptor; size = sizeof manufacturer_descriptor; break;
        case 0x0302: descriptor = product_descriptor; size = sizeof product_descriptor; break;
        default: break;
        }
    } else if (setup[0] == 0u && setup[1] == 5u) {
        pending_address = (uint8_t)value;
    } else if (setup[0] == 0u && setup[1] == 9u && value <= 1u) {
        pending_config = (uint8_t)(value + 1u);
    } else if (setup[0] == 0x80u && setup[1] == 8u) {
        ep0_tx[0] = configured;
        descriptor = ep0_tx; size = 1u;
    } else if ((setup[0] == 0x80u || setup[0] == 0x81u ||
                setup[0] == 0x82u) && setup[1] == 0u) {
        ep0_tx[0] = ep0_tx[1] = 0u;
        descriptor = ep0_tx; size = 2u;
    } else if (setup[0] == 0x81u && setup[1] == 10u) {
        ep0_tx[0] = 0u;
        descriptor = ep0_tx; size = 1u;
    }
    if (descriptor) {
        if (size > length) size = length;
        ep0_data = descriptor;
        ep0_remaining = size;
        uint16_t first = size > sizeof ep0_tx ? sizeof ep0_tx : size;
        if (ep0_data != ep0_tx) memcpy(ep0_tx, ep0_data, first);
        ep0_data += first;
        ep0_remaining -= first;
        /* Prime both phases together. The status OUT follows the data IN. */
        schedule(0u, 1u, 1u, ep0_tx, first);
        schedule(0u, 0u, 0u, ep0_rx, 0u);
        ep0_pending = 2u;
    } else {
        schedule(0u, 1u, 1u, ep0_tx, 0u);
        ep0_pending = 1u;
    }
}

void hal_usb_midi_pump(void)
{
    if (!configured || tx_busy || tx_head == tx_tail) return;
    unsigned bytes = 0u;
    while (tx_tail != tx_head && bytes < sizeof midi_tx) {
        memcpy(midi_tx + bytes, tx_ring + tx_tail * 4u, 4u);
        tx_tail = (uint16_t)((tx_tail + 1u) & (TX_RING - 1u));
        bytes += 4u;
    }
    tx_busy = 1u;
    schedule(1u, 1u, 3u, midi_tx, (uint16_t)bytes);
}

void hal_usb_poll(void)
{
    uint32_t status = *reg(USB, USBSTS);
    if (status) *reg(USB, USBSTS) = status;
    if (status & (1u << 6)) reset_schedule(1);
    if (*reg(USB, EPSETUPSR) & EP0_OUT) handle_setup();
    uint32_t done = *reg(USB, EPCOMPLETE);
    if (done) {
        *reg(USB, EPCOMPLETE) = done; /* one W1C write for both EP0 phases */
        if ((done & EP0_IN) && ep0_pending) {
            if (ep0_remaining) {
                uint16_t count = ep0_remaining > sizeof ep0_tx ?
                                 sizeof ep0_tx : ep0_remaining;
                memcpy(ep0_tx, ep0_data, count);
                ep0_data += count;
                ep0_remaining -= count;
                schedule(0u, 1u, 1u, ep0_tx, count);
            } else {
                if (pending_address)
                    *reg(USB, DEVICEADDR) = (uint32_t)pending_address << 25;
                pending_address = 0u;
                if (pending_config) {
                    configured = (uint8_t)(pending_config - 1u);
                    hal_usb_midi_reset();
                    if (configured) {
                        schedule(1u, 0u, 2u, midi_rx, sizeof midi_rx);
                        rx_busy = 1u;
                    }
                }
                pending_config = 0u;
                ep0_pending = 0u;
            }
        }
        if (done & EP1_OUT) {
            cache_range(dtd[2], 32u, 1);
            cache_range(midi_rx, sizeof midi_rx, 1);
            uint16_t remaining = (uint16_t)((dtd[2][1] >> 16) & 0x7fffu);
            if (rx_busy && remaining <= sizeof midi_rx)
                receive_midi((uint16_t)(sizeof midi_rx - remaining));
            if (configured) schedule(1u, 0u, 2u, midi_rx, sizeof midi_rx);
        }
        if (done & EP1_IN) tx_busy = 0u;
    }
    hal_usb_midi_pump();
}

void hal_usb_handler(void) { hal_usb_poll(); }
bool hal_usb_configured(void) { return configured != 0u; }
uint32_t hal_usb_midi_clock_count(void) { return clock_count; }
uint32_t hal_usb_midi_last_clock_us(void) { return last_clock_us; }
int hal_usb_midi_send_msg(const midi_msg_t *msg)
{
    if (!configured || !msg) return -1;
    uint8_t packets[MIDI_SYSEX_MAX * 2u];
    int n = midi_usb_encode(0u, msg, packets, sizeof packets);
    if (n <= 0 || (unsigned)n >= TX_RING) { stats.tx_dropped++; return -1; }
    uint32_t state = irq_lock();
    unsigned space = (tx_tail - tx_head - 1u) & (TX_RING - 1u);
    if ((unsigned)n > space) {
        stats.tx_dropped++;
        irq_unlock(state);
        return -1;
    }
    for (int i = 0; i < n; ++i) {
        memcpy(tx_ring + tx_head * 4u, packets + i * 4u, 4u);
        tx_head = (uint16_t)((tx_head + 1u) & (TX_RING - 1u));
    }
    stats.tx_packets += (uint32_t)n;
    stats.tx_bytes += (uint32_t)n * 4u;
    stats.tx_messages++;
    irq_unlock(state);
    return 0;
}
int hal_usb_midi_poll_msg(midi_msg_t *out)
{
    if (!out || rx_tail == rx_head) return 0;
    *out = rx_queue[rx_tail].msg;
    rx_tail = (uint8_t)((rx_tail + 1u) & (RX_QUEUE - 1u));
    return 1;
}
void hal_usb_midi_get_stats(hal_usb_midi_stats_t *out)
{ if (out) *out = stats; }
void hal_usb_midi_debug(uint32_t out[6])
{ if (out) { out[0] = *reg(USB, USBSTS); out[1] = *reg(USB, EPSETUPSR);
    out[2] = *reg(USB, EPCOMPLETE); out[3] = *reg(USB, ENDPTCTRL1);
    out[4] = configured; out[5] = stats.rx_packets; } }
void hal_usb_midi_debug2(uint32_t out[8])
{ if (out) { for (unsigned i = 0; i < 8u; i++) out[i] = qh[2][i]; } }
