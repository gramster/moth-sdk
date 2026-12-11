/* SPDX-License-Identifier: MIT */
/* Exercise the same DIN MIDI API that the Moth composer calls. */
#include "hal_board.h"
#include "hal_midi_uart.h"
#include "hal_time_imx.h"

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *board = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = board->id;
    marker[2] = board->app_origin;
    marker[3] = board->ext_ram_base;
    marker[4] = 0u;
    hal_time_imx_init();
    hal_midi_uart_init();
    __asm volatile("cpsie i" ::: "memory");
    midi_msg_t note = {0};
    note.type = MIDI_MSG_NOTE_ON;
    note.data1 = 0x40u;
    note.data2 = 0x7fu;
    if (hal_midi_uart_send(&note) != 0) {
        marker[4] = 0x10u;
        for (;;) { }
    }
    for (;;) {
        midi_msg_t received;
        if (hal_midi_uart_poll(&received) &&
            received.type == MIDI_MSG_CC && received.channel == 0u &&
            received.data1 == 7u && received.data2 == 100u) {
            hal_midi_uart_stats_t stats;
            hal_midi_uart_stats(&stats);
            marker[5] = stats.tx_bytes;
            marker[6] = stats.rx_bytes;
            marker[4] = stats.tx_bytes == 3u && stats.rx_bytes == 3u
                ? 0x4d494449u : 0x20u;
        }
    }
}
