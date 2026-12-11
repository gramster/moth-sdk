/* SPDX-License-Identifier: MIT */
/* Public Play audio callback through codec + SAI DMA on M7 emulator boards. */
#include "hal_board.h"
#include "hal_i2c.h"
#include "hal_time_imx.h"
#include "play_hal.h"
#include <stdint.h>

static volatile uint32_t callbacks;

static void render(float *left, float *right, size_t frames)
{
    for (size_t i = 0u; i < frames; ++i) left[i] = right[i] = 0.0f;
    callbacks++;
}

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
    if (hal_time_imx_calibrate_cycles_per_us() == 0u) {
        marker[4] = 0xbad00001u;
        for (;;) { }
    }
    hal_i2c_init();
    /* Probe binaries exclude .data, including the I2C timeout initializer. */
    hal_i2c_set_timeout_us(500u);
    hal_audio_start(render);
    marker[5] = hal_audio_codec_id;
    marker[6] = hal_audio_codec_rc;
    if (hal_audio_codec_rc != 0u) {
        marker[4] = 0xbad00002u;
        for (;;) { }
    }
    uint16_t ana = 0u;
    if (hal_i2c_read_reg16(0u, 0x0au, 0x0024u, &ana) != 0 ||
        ana != 0x0136u) {
        marker[4] = 0xbad00004u;
        for (;;) { }
    }
    hal_audio_amp(1);
    if (hal_i2c_read_reg16(0u, 0x0au, 0x0024u, &ana) != 0 ||
        ana != 0x0126u) {
        marker[4] = 0xbad00005u;
        for (;;) { }
    }
    hal_audio_amp(0);
    if (hal_i2c_read_reg16(0u, 0x0au, 0x0024u, &ana) != 0 ||
        ana != 0x0136u) {
        marker[4] = 0xbad00006u;
        for (;;) { }
    }
    for (uint32_t tries = 0u; tries < 100000000u; ++tries) {
        if (callbacks >= 4u && hal_audio_output_gain_q15() == 32768u) {
            marker[7] = callbacks;
            marker[8] = hal_audio_irq_count;
            marker[9] = hal_audio_cb_count;
            marker[4] = hal_audio_codec_id == 0xa011u &&
                hal_audio_cb_count >= 4u && hal_audio_irq_count >= 4u &&
                hal_audio_output_gain_q15() == 32768u ?
                0x41554421u : 0xbad00003u; /* AUD! */
            break;
        }
    }
    for (;;) { }
}
