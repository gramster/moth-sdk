/* SPDX-License-Identifier: MIT */
/* PlayEmu USB1 host enumeration and MIDI IN transfer probe. */
#include "play_hal.h"
#include "hal_usb_midi.h"
#include "hal_time_imx.h"

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    marker[0] = 0x4d4f5448u;
    marker[1] = 0u;
    marker[2] = 0u;
    marker[3] = 0u;
    marker[4] = 0u;
    marker[5] = 0xffffffffu;
    marker[6] = 0u;
    hal_time_imx_init();
    hal_usb_init();
    for (uint32_t i = 0; i < 100000000u; i++) {
        hal_usb_poll();
        if (hal_usb_configured()) {
            marker[4] = 0x55534221u; /* USB! */
            for (uint32_t j = 0; j < 100000000u; j++) {
                hal_usb_poll();
                midi_msg_t received;
                if (hal_usb_midi_poll_msg(&received) &&
                    received.type == MIDI_MSG_NOTE_ON &&
                    received.channel == 0u && received.data1 == 61u &&
                    received.data2 == 101u)
                {
                    marker[6] = 0x4d494449u; /* MIDI */
                    midi_msg_t note = { .type = MIDI_MSG_NOTE_ON,
                                        .channel = 0, .data1 = 60, .data2 = 100 };
                    marker[5] = (uint32_t)hal_usb_midi_send_msg(&note);
                }
            }
            break;
        }
    }
    for (;;) hal_usb_poll();
}
