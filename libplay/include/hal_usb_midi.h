/* SPDX-License-Identifier: MIT */
/* hal_usb_midi.h -- USB-MIDI class API.
 *
 * This API is compiled only when the image defines HAL_USB_MIDI=1.  The
 * K66 exposes a vendor debug interface plus MIDIStreaming. The RT boards
 * expose a MIDI-only USB1 device with bulk EP1 OUT / EP1 IN. Applications
 * use the same message API on each board.
 *
 * SysEx: a message returned by hal_usb_midi_poll_msg() points into the
 * driver's RX queue.  Consume it before the next poll.
 */
#pragma once

#include <stdint.h>
#include "midi.h"

typedef struct {
    uint32_t rx_bytes;
    uint32_t tx_bytes;
    uint32_t rx_packets;
    uint32_t tx_packets;
    uint32_t rx_messages;
    uint32_t tx_messages;
    uint32_t rx_dropped;
    uint32_t tx_dropped;
    uint32_t rx_malformed;
} hal_usb_midi_stats_t;

void hal_usb_midi_init(void);
void hal_usb_midi_reset(void);   /* SET_CONFIGURATION: toggle/ring/stats reset */
void hal_usb_midi_pump(void);
uint32_t hal_usb_midi_clock_count(void);           /* F8 count since init */
uint32_t hal_usb_midi_last_clock_us(void);         /* RX time of the last F8 */
int  hal_usb_midi_send_msg(const midi_msg_t *m);   /* 0, or -1 if TX is full */
int  hal_usb_midi_poll_msg(midi_msg_t *out);       /* 1 if a message was read */
void hal_usb_midi_get_stats(hal_usb_midi_stats_t *s);
/* Diagnostic words are backend-specific; do not parse them in applications. */
void hal_usb_midi_debug(uint32_t out[6]);
void hal_usb_midi_debug2(uint32_t out[8]);   /* EP3 buffer state (BUG_HUNT 42) */
/* Host command inject (EP0 vendor request 0x4E, see hal_debug.h): pops one
 * queued (wValue, wIndex) pair; 0 when the ring is empty. */
#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
int hal_usb_inject_pop(uint16_t *value, uint16_t *index);
#endif
