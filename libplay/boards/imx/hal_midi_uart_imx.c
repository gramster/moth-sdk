/* SPDX-License-Identifier: MIT */
/* DIN MIDI for Play RT/Play+: LPUART4 on GPIO_SD_B1_00/01. The public
 * parser/queue API matches the K66 backend in libplay/src/hal_midi_uart.c. */
#include "play_hal.h"
#include "hal_midi_uart.h"
#include "hal_exception_imx.h"
#include "hal_timer.h"
#include <string.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for this MIDI backend"
#endif

#define CCM_BASE 0x400fc000u
#define UART_BASE 0x40190000u
#define UART_IRQ 23u
#define STAT_PF (1u << 16)
#define STAT_FE (1u << 17)
#define STAT_NF (1u << 18)
#define STAT_OR (1u << 19)
#define STAT_RDRF (1u << 21)
#define STAT_TDRE (1u << 23)
#define CTRL_RE (1u << 18)
#define CTRL_TE (1u << 19)
#define CTRL_RIE (1u << 21)
#define CTRL_TIE (1u << 23)

static volatile uint8_t rx_ring[HAL_MIDI_UART_RX_RING];
static volatile uint16_t rx_head, rx_tail;
static volatile uint8_t tx_ring[HAL_MIDI_UART_TX_RING];
static volatile uint16_t tx_head, tx_tail;
static midi_parser_t parser;
static midi_encoder_t encoder;
static hal_midi_uart_stats_t stats;
static volatile uint32_t last_clock_us, clock_count;

static volatile uint32_t *reg(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}

static uint32_t irq_lock(void)
{
    uint32_t old;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(old) :: "memory");
    return old;
}

static void irq_unlock(uint32_t old)
{
    __asm volatile("msr primask, %0" :: "r"(old) : "memory");
}

static uint16_t next(uint16_t index, uint16_t size)
{
    return (index + 1u) & (size - 1u);
}

void hal_midi_uart_init(void)
{
    uint32_t old = irq_lock();
    /* 24 MHz crystal / (16 * 48) = 31,250 baud. Both M7 stock images
     * route DIN MIDI through LPUART4, including TX and RX pad muxes. */
    *reg(CCM_BASE + 0x6cu) &= ~(3u << 24);
    *reg(CCM_BASE + 0x24u) = (*reg(CCM_BASE + 0x24u) & ~0x7fu) | 0x40u;
    *reg(CCM_BASE + 0x6cu) |= 3u << 24;
    *reg(0x401f81d4u) = 4u; /* GPIO_SD_B1_00 TXD */
    *reg(0x401f81d8u) = 4u; /* GPIO_SD_B1_01 RXD */
    *reg(0x401f8544u) = 0u;
    *reg(0x401f8540u) = 0u;
    *reg(0x401f83c4u) = 0x10b0u;
    *reg(0x401f83c8u) = 0x10b0u;
    *reg(UART_BASE + 0x18u) = 0u;
    *reg(UART_BASE + 0x08u) = 2u; /* GLOBAL.RST */
    *reg(UART_BASE + 0x08u) = 0u;
    *reg(UART_BASE + 0x0cu) = 0u;
    *reg(UART_BASE + 0x10u) = (15u << 24) | 48u;
    *reg(UART_BASE + 0x2cu) = 0u;
    *reg(UART_BASE + 0x28u) = (1u << 3) | (1u << 14);
    *reg(UART_BASE + 0x14u) = STAT_OR | STAT_NF | STAT_FE | STAT_PF;
    rx_head = rx_tail = tx_head = tx_tail = 0u;
    last_clock_us = clock_count = 0u;
    memset(&stats, 0, sizeof stats);
    midi_parser_init(&parser);
    midi_encoder_init(&encoder, false);
    (void)hal_irq_imx_set_handler(UART_IRQ, hal_midi_uart_handler);
    (void)hal_irq_priority_set(HAL_IRQ_PRIO_DIN_MIDI, 0x40u);
    *reg(0xe000e280u) = 1u << UART_IRQ; /* clear pending */
    *reg(0xe000e100u) = 1u << UART_IRQ; /* enable */
    *reg(UART_BASE + 0x18u) = CTRL_RE | CTRL_TE | CTRL_RIE;
    irq_unlock(old);
}

void hal_midi_uart_handler(void)
{
    for (unsigned i = 0; i < 32u; i++) {
        uint32_t status = *reg(UART_BASE + 0x14u);
        if (status & (STAT_OR | STAT_NF | STAT_FE | STAT_PF)) {
            if (status & STAT_OR) stats.rx_overrun++;
            if (status & STAT_NF) stats.rx_noise++;
            if (status & STAT_FE) stats.rx_framing++;
            if (status & STAT_PF) stats.rx_parity++;
            *reg(UART_BASE + 0x14u) = status &
                (STAT_OR | STAT_NF | STAT_FE | STAT_PF);
        }
        if (status & STAT_RDRF) {
            uint8_t byte = (uint8_t)*reg(UART_BASE + 0x1cu);
            stats.rx_bytes++;
            if (byte == 0xf8u) {
                last_clock_us = (uint32_t)hal_micros();
                clock_count++;
            }
            uint16_t head = next(rx_head, HAL_MIDI_UART_RX_RING);
            if (head == rx_tail) stats.rx_dropped++;
            else { rx_ring[rx_head] = byte; rx_head = head; }
        }
        if ((status & STAT_TDRE) && (*reg(UART_BASE + 0x18u) & CTRL_TIE)) {
            if (tx_tail != tx_head) {
                *reg(UART_BASE + 0x1cu) = tx_ring[tx_tail];
                tx_tail = next(tx_tail, HAL_MIDI_UART_TX_RING);
                stats.tx_bytes++;
            } else {
                *reg(UART_BASE + 0x18u) &= ~CTRL_TIE;
            }
        }
        if (!(status & STAT_RDRF) &&
            (tx_tail == tx_head || !(status & STAT_TDRE))) break;
    }
}

int hal_midi_uart_send(const midi_msg_t *message)
{
    if (!message) return -1;
    uint8_t bytes[3];
    const uint8_t *data = bytes;
    int len;
    if (message->type == MIDI_MSG_SYSEX) {
        if (!message->sysex || message->sysex_len < 2u) return -1;
        data = message->sysex;
        len = message->sysex_len;
    } else {
        len = midi_encode(&encoder, message, bytes, sizeof bytes);
        if (len <= 0) return -1;
    }
    uint32_t old = irq_lock();
    uint16_t space = (tx_tail - tx_head - 1u) & (HAL_MIDI_UART_TX_RING - 1u);
    if ((unsigned)len > space) {
        stats.tx_dropped++;
        irq_unlock(old);
        return -1;
    }
    for (int i = 0; i < len; i++) {
        tx_ring[tx_head] = data[i];
        tx_head = next(tx_head, HAL_MIDI_UART_TX_RING);
    }
    stats.tx_messages++;
    *reg(UART_BASE + 0x18u) |= CTRL_TIE;
    irq_unlock(old);
    return 0;
}

int hal_midi_uart_poll(midi_msg_t *out)
{
    if (!out) return 0;
    for (;;) {
        uint32_t old = irq_lock();
        if (rx_tail == rx_head) { irq_unlock(old); return 0; }
        uint8_t byte = rx_ring[rx_tail];
        rx_tail = next(rx_tail, HAL_MIDI_UART_RX_RING);
        irq_unlock(old);
        if (midi_parser_feed(&parser, byte, out)) {
            stats.rx_messages++;
            return 1;
        }
    }
}

uint32_t hal_midi_uart_last_clock_us(void) { return last_clock_us; }
uint32_t hal_midi_uart_clock_count(void) { return clock_count; }

void hal_midi_uart_stats(hal_midi_uart_stats_t *out)
{
    if (!out) return;
    uint32_t old = irq_lock();
    *out = stats;
    irq_unlock(old);
}
