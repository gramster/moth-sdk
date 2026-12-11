/* SPDX-License-Identifier: MIT */
/* Play RT / Play+ audio output through the platform SAI, eDMA and codec APIs.
 * The application supplies only planar float blocks and output preferences. */
#include "play_hal.h"
#include "audio_out_core.h"
#include "hal_cpu.h"
#include "hal_sai_imx.h"
#include "hal_sgtl5000.h"
#include "hal_timer.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for this audio backend"
#endif

static int16_t audio_ring[4u * HAL_BLOCK_FRAMES]
    __attribute__((section(".dma.buffer"), aligned(32)));
static float planar_left[HAL_BLOCK_FRAMES];
static float planar_right[HAL_BLOCK_FRAMES];
static hal_audio_cb application_callback;
static hal_sgtl5000_t codec;
static uint32_t gain_q15, target_q15, step_q15;
static float last_db;
static uint8_t muted;
static uint8_t codec_ready;
static uint32_t selected_outputs = HAL_AUDIO_OUT_HP;

volatile uint32_t hal_audio_buffer_addr;
volatile uint32_t hal_audio_irq_count;
volatile uint32_t hal_audio_cb_count;
volatile uint32_t hal_audio_underruns;
volatile uint32_t hal_audio_cb_cycles_last;
volatile uint32_t hal_audio_cb_cycles_max;
volatile uint32_t hal_audio_cb_cycles_min;
volatile uint32_t hal_audio_cb_cycles_sum;
volatile uint32_t hal_audio_convert_cycles_last;
volatile uint32_t hal_audio_convert_cycles_max;
volatile uint32_t hal_audio_convert_cycles_min;
volatile uint32_t hal_audio_convert_cycles_sum;
volatile uint32_t hal_audio_isr_cycles_last;
volatile uint32_t hal_audio_isr_cycles_max;
volatile uint32_t hal_audio_isr_cycles_min;
volatile uint32_t hal_audio_isr_cycles_sum;
volatile uint32_t hal_audio_codec_id;
volatile uint32_t hal_audio_codec_rc;

static volatile uint32_t *r32(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}

static void control_pin_init(void)
{
    /* Stock Play+ AD_B1_07 / GPIO1_IO23 codec control line. */
    *r32(0x400fc06cu) |= 3u << 26;
    *r32(0x401b8000u) |= 1u << 23;
    *r32(0x401b8004u) |= 1u << 23;
    *r32(0x401f8118u) = 5u;
    *r32(0x401f8308u) = 0x10b0u;
}

static void codec_control(int high, void *context)
{
    (void)context;
    if (high) *r32(0x401b8000u) |= 1u << 23;
    else *r32(0x401b8000u) &= ~(1u << 23);
}

static void codec_delay(uint32_t ms, void *context)
{
    (void)context;
    uint64_t deadline = hal_micros() + (uint64_t)ms * 1000u;
    while (hal_micros() < deadline) { }
}

static void record_cycles(volatile uint32_t *last,
                          volatile uint32_t *maximum,
                          volatile uint32_t *minimum,
                          volatile uint32_t *sum, uint32_t delta)
{
    *last = delta;
    *sum += delta;
    if (delta > *maximum) *maximum = delta;
    if (delta < *minimum) *minimum = delta;
}

static void audio_refill(int16_t *half, uint32_t frames, void *context)
{
    (void)context;
    uint32_t isr_start = hal_cpu_cycles();
    hal_audio_irq_count++;
    if (application_callback) {
        uint32_t start = hal_cpu_cycles();
        application_callback(planar_left, planar_right, frames);
        record_cycles(&hal_audio_cb_cycles_last, &hal_audio_cb_cycles_max,
                      &hal_audio_cb_cycles_min, &hal_audio_cb_cycles_sum,
                      hal_cpu_cycles() - start);
        hal_audio_cb_count++;
        start = hal_cpu_cycles();
        audio_out_interleave_i16(planar_left, planar_right, half, frames,
                                  &gain_q15, target_q15, step_q15);
        record_cycles(&hal_audio_convert_cycles_last,
                      &hal_audio_convert_cycles_max,
                      &hal_audio_convert_cycles_min,
                      &hal_audio_convert_cycles_sum, hal_cpu_cycles() - start);
    } else {
        for (uint32_t i = 0u; i < 2u * frames; ++i) half[i] = 0;
    }
    record_cycles(&hal_audio_isr_cycles_last, &hal_audio_isr_cycles_max,
                  &hal_audio_isr_cycles_min, &hal_audio_isr_cycles_sum,
                  hal_cpu_cycles() - isr_start);
}

static void audio_error(uint32_t code, void *context)
{
    (void)context;
    hal_audio_underruns++;
    hal_audio_codec_rc = 0x400u | code;
}

void hal_audio_reset_stats(void)
{
    hal_audio_cb_cycles_last = hal_audio_cb_cycles_max =
        hal_audio_cb_cycles_sum = 0u;
    hal_audio_convert_cycles_last = hal_audio_convert_cycles_max =
        hal_audio_convert_cycles_sum = 0u;
    hal_audio_isr_cycles_last = hal_audio_isr_cycles_max =
        hal_audio_isr_cycles_sum = 0u;
    hal_audio_cb_cycles_min = hal_audio_convert_cycles_min =
        hal_audio_isr_cycles_min = 0xffffffffu;
}

void hal_audio_start(hal_audio_cb cb)
{
    if (hal_sai_imx_init() != 0) {
        hal_audio_codec_rc = 2u;
        return;
    }
    hal_sai_imx_stop();
    application_callback = cb;
    hal_audio_buffer_addr = (uint32_t)(uintptr_t)audio_ring;
    hal_audio_irq_count = hal_audio_cb_count = hal_audio_underruns = 0u;
    hal_audio_codec_id = hal_audio_codec_rc = 0u;
    gain_q15 = target_q15 = step_q15 = 0u;
    last_db = 0.0f;
    muted = 0u;
    codec_ready = 0u;
    selected_outputs = HAL_AUDIO_OUT_HP;
    hal_audio_reset_stats();
    for (uint32_t i = 0u; i < 4u * HAL_BLOCK_FRAMES; ++i)
        audio_ring[i] = 0;
    if (!cb) { hal_audio_codec_rc = 1u; return; }
    control_pin_init();
    hal_sgtl5000_bind(&codec, 0u, 0x0au);
    int rc = hal_sgtl5000_prepare_muted(&codec, 32u, codec_delay,
                                        codec_control, 0);
    hal_audio_codec_id = codec.chip_id;
    if (rc != 0) {
        hal_audio_codec_rc = (uint32_t)(-rc) | ((uint32_t)codec.failed_register << 16);
        return;
    }
    codec_ready = 1u;
    rc = hal_sai_imx_dma_start(audio_ring, HAL_BLOCK_FRAMES,
                               audio_refill, audio_error, 0);
    if (rc != 0) {
        hal_audio_codec_rc = 0x100u | (uint32_t)(-rc);
        (void)hal_sgtl5000_mute_headphones(&codec);
        return;
    }
    target_q15 = 32768u;
    step_q15 = audio_out_ramp_step(0u, target_q15,
                                   AUDIO_OUT_RAMP_FRAMES);
}

void hal_audio_amp(int on)
{
    if (!codec_ready) return;
    if (on && !muted && (selected_outputs & HAL_AUDIO_OUT_HP)) {
        if (hal_sgtl5000_enable_headphones(&codec, 0x18u) != 0)
            hal_audio_codec_rc = 0x200u;
    } else {
        if (hal_sgtl5000_mute_headphones(&codec) != 0)
            hal_audio_codec_rc = 0x201u;
    }
}

void hal_audio_path(uint16_t sss)
{
    if (codec_ready && hal_sgtl5000_write(&codec, 0x000au, sss) != 0)
        hal_audio_codec_rc = 0x300u;
}

void hal_audio_output_set_db(float db)
{
    if (db < AUDIO_OUT_DB_MIN) db = AUDIO_OUT_DB_MIN;
    if (db > AUDIO_OUT_DB_MAX) db = AUDIO_OUT_DB_MAX;
    last_db = db;
    if (!muted) {
        target_q15 = audio_out_db_to_q15(db);
        step_q15 = audio_out_ramp_step(gain_q15, target_q15,
                                       AUDIO_OUT_RAMP_FRAMES);
    }
}

void hal_audio_output_mute(int mute)
{
    muted = mute ? 1u : 0u;
    target_q15 = muted ? 0u : audio_out_db_to_q15(last_db);
    step_q15 = audio_out_ramp_step(gain_q15, target_q15,
                                   AUDIO_OUT_RAMP_FRAMES);
}

void hal_audio_output_select(uint32_t mask)
{
    uint16_t ana;
    selected_outputs = mask & HAL_AUDIO_OUT_BOTH;
    if (!codec_ready || hal_sgtl5000_read(&codec, 0x0024u, &ana) != 0)
        return;
    ana = audio_out_ana_ctrl(ana, selected_outputs);
    if (hal_sgtl5000_write(&codec, 0x0024u, ana) != 0)
        hal_audio_codec_rc = 0x301u;
}

uint32_t hal_audio_output_gain_q15(void) { return gain_q15; }
float hal_audio_output_db(void) { return last_db; }

static uint32_t audio_period_cycles(void)
{
    return (uint32_t)(((uint64_t)HAL_BLOCK_FRAMES *
        hal_cpu_cycles_per_us() * 1000000u) / HAL_SAMPLE_RATE);
}

uint32_t hal_audio_load(void)
{
    uint32_t period = audio_period_cycles();
    return period ? (uint32_t)(((uint64_t)hal_audio_cb_cycles_max * 10000u) /
                               period) : 0u;
}
uint32_t hal_audio_load_avg(void)
{
    uint32_t period = audio_period_cycles();
    return period && hal_audio_cb_count ?
        (uint32_t)((((uint64_t)hal_audio_cb_cycles_sum / hal_audio_cb_count) *
                    10000u) / period) : 0u;
}
uint32_t hal_audio_load_min(void)
{
    uint32_t period = audio_period_cycles();
    return period && hal_audio_cb_cycles_min != 0xffffffffu ?
        (uint32_t)(((uint64_t)hal_audio_cb_cycles_min * 10000u) / period) : 0u;
}
