/* SPDX-License-Identifier: MIT */
#include "hal_led_frame_imx.h"

/* Each stock entry has three 16-byte runs. A run has one leading zero bit,
 * eight value bits (MSB first), then seven zero bits. LPSPI4 shifts each
 * symbol LSB first; 0x07 and 0x3f are the stock waveform symbols. */
void hal_led_frame_imx_encode(uint8_t *wire, const uint8_t *channels)
{
    for (unsigned entry = 0; entry < HAL_LED_IMX_ENTRIES; entry++) {
        for (unsigned channel = 0; channel < 3u; channel++) {
            uint8_t value = channels[entry * 3u + channel];
            uint8_t *run = wire + entry * HAL_LED_IMX_ENTRY_BYTES +
                           channel * 16u;
            run[0] = 0x3fu;
            for (unsigned bit = 0; bit < 8u; bit++) {
                run[bit + 1u] = (value & (0x80u >> bit)) ? 0x07u : 0x3fu;
            }
            for (unsigned bit = 9u; bit < 16u; bit++) run[bit] = 0x3fu;
        }
    }
}
