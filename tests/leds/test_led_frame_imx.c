/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hal_led_frame_imx.h"

int main(int argc, char **argv)
{
    uint8_t channels[HAL_LED_IMX_ENTRIES * 3u] = {0};
    uint8_t wire[HAL_LED_IMX_FRAME_BYTES];
    channels[0] = 0x81u;
    channels[1] = 0x55u;
    channels[HAL_LED_IMX_ENTRIES * 3u - 1u] = 0x80u;
    hal_led_frame_imx_encode(wire, channels);
    assert(wire[0] == 0x3fu && wire[1] == 0x07u && wire[8] == 0x07u);
    assert(wire[9] == 0x3fu && wire[15] == 0x3fu);
    for (unsigned bit = 0; bit < 8u; bit++) {
        assert(wire[17u + bit] == ((bit & 1u) ? 0x07u : 0x3fu));
    }
    for (unsigned i = 48u; i < HAL_LED_IMX_FRAME_BYTES - 16u; i++) {
        assert(wire[i] == 0x3fu);
    }
    assert(wire[HAL_LED_IMX_FRAME_BYTES - 16u] == 0x3fu);
    assert(wire[HAL_LED_IMX_FRAME_BYTES - 15u] == 0x07u);
    for (unsigned i = HAL_LED_IMX_FRAME_BYTES - 14u;
         i < HAL_LED_IMX_FRAME_BYTES; i++) assert(wire[i] == 0x3fu);

    /* Optional local stock capture. The capture stays outside this repo. */
    if (argc > 1) {
        FILE *file = fopen(argv[1], "rb");
        assert(file != NULL);
        uint8_t captured[HAL_LED_IMX_FRAME_BYTES];
        assert(fread(captured, 1, sizeof captured, file) == sizeof captured);
        assert(fgetc(file) == EOF);
        fclose(file);
        memset(channels, 0, sizeof channels);
        for (unsigned entry = 0; entry < HAL_LED_IMX_ENTRIES; entry++) {
            for (unsigned channel = 0; channel < 3u; channel++) {
                const uint8_t *run = captured + entry * 48u + channel * 16u;
                uint8_t value = 0;
                for (unsigned bit = 1u; bit <= 8u; bit++) {
                    assert(run[bit] == 0x07u || run[bit] == 0x3fu);
                    value = (uint8_t)((value << 1u) | (run[bit] == 0x07u));
                }
                channels[entry * 3u + channel] = value;
            }
        }
        hal_led_frame_imx_encode(wire, channels);
        assert(memcmp(wire, captured, sizeof wire) == 0);
    }
    return 0;
}
