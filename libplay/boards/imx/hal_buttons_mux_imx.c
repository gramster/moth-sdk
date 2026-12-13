/* SPDX-License-Identifier: MIT */
/* Play RT/Play+ button and knob scan. GPIO2[25,24,16,17] select the
 * shared four-bit mux; GPIO1_IO14 reads its active-low button output.
 * ADC1 channels 13 and 5 read the two knob axes, as observed in the stock
 * Play RT and Play+ firmware ADC traces. The pin route is supported
 * by the Play+ stock pin inventory and PlayEmu model; physical control
 * positions and analog direction still require device validation. */
#include "play_hal.h"
#include "hal_buttons_mux.h"
#include "hal_knobs.h"
#include "hal_knobs15.h"
#include "hal_timer.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for the i.MX control backend"
#endif

#define GPIO1 0x401b8000u
#define GPIO2 0x401bc000u
#define ADC1 0x400c4000u
#define SELECT_MASK ((1u << 25) | (1u << 24) | (1u << 16) | (1u << 17))
#define BUTTON_COUNT 12u
#define MUX_COUNT 15u

static const uint8_t button_codes[BUTTON_COUNT] =
    {2, 3, 4, 5, 11, 6, 12, 7, 8, 9, 10, 13};
static const char *const button_names[BUTTON_COUNT] = {
    "screen1", "right1", "right2", "screen2", "right3", "right4",
    "encoder_push", "screen3", "screen4", "screen5", "right6", "right5"
};
static uint8_t button_for_code[16];
static uint8_t last_raw[BUTTON_COUNT], stable[BUTTON_COUNT];
static uint8_t debounce[BUTTON_COUNT];
static uint8_t pending_code, pending_axis, next_code, next_axis;
static uint8_t pending_valid, scan_ready, settle_lock;
static uint32_t last_tick_ms, adc_timeouts;
static uint32_t select_mismatches[4];
static uint8_t adc_wait_ticks;
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
static uint32_t direct_last_ms;
static uint8_t direct_level;
static volatile uint32_t direct_events;
#endif

static volatile uint32_t *reg(uint32_t base, uint32_t offset)
{ return (volatile uint32_t *)(uintptr_t)(base + offset); }

static void mux_select(uint8_t code)
{
    uint32_t bits = ((uint32_t)(code & 1u) << 25) |
                    ((uint32_t)((code >> 1) & 1u) << 24) |
                    ((uint32_t)((code >> 2) & 1u) << 16) |
                    ((uint32_t)((code >> 3) & 1u) << 17);
    /* Stock Play+ writes GPIO DR_CLEAR/DR_SET for these four pins. Keep
     * other GPIO2 outputs untouched while the control scan is running. */
    *reg(GPIO2, 0x88u) = SELECT_MASK & ~bits;
    *reg(GPIO2, 0x84u) = bits;
}

static void mux_check(uint8_t code)
{
    static const uint8_t pins[4] = {25u, 24u, 16u, 17u};
    /* PSR reads zero for these output-only pads on the physical Play+.
     * Check the programmed level and direction, not the input buffer. */
    uint32_t dr = *reg(GPIO2, 0u);
    uint32_t gdir = *reg(GPIO2, 4u);
    for (unsigned bit = 0; bit < 4u; ++bit)
        if ((((dr >> pins[bit]) & 1u) != ((code >> bit) & 1u) ||
             ((gdir >> pins[bit]) & 1u) == 0u) &&
            select_mismatches[bit] != UINT32_MAX)
            select_mismatches[bit]++;
}

void hal_knobs_init(void)
{
    *reg(0x400fc000u, 0x6cu) |= 3u << 16; /* CCM CCGR1 CG8: ADC1 */
    *reg(ADC1, 0x08u) = 4u; /* 12-bit, bus clock */
    *reg(ADC1, 0x48u) = 0u; /* no averaging/calibration */
    hal_knobs15_init();
}

int hal_knobs_adc_start(uint8_t channel)
{
    if (channel != HAL_KNOBS15_ADC_A && channel != HAL_KNOBS15_ADC_B)
        return -1;
    *reg(ADC1, 0x00u) = channel == HAL_KNOBS15_ADC_A ? 13u : 5u;
    return 0;
}

int hal_knobs_adc_ready(void) { return (*reg(ADC1, 0x20u) & 1u) != 0u; }
uint16_t hal_knobs_adc_result(void)
{ return (uint16_t)(*reg(ADC1, 0x24u) & 0x0fffu); }

uint16_t hal_knobs_adc(int channel)
{
    if (channel < 0 || hal_knobs_adc_start((uint8_t)channel) != 0) return 0u;
    for (uint32_t i = 0; i < 200000u && !hal_knobs_adc_ready(); ++i) { }
    return hal_knobs_adc_result();
}

void hal_buttons_mux_init(void)
{
    scan_ready = 0u;
    /* This init runs before the encoder backend. Enable the clocks for the
     * GPIO blocks and pin mux here instead of inheriting loader state. */
    *reg(0x400fc000u, 0x68u) |= 3u << 30; /* CCGR0 CG15: GPIO2 */
    *reg(0x400fc000u, 0x6cu) |= 3u << 26; /* CCGR1 CG13: GPIO1 */
    *reg(0x400fc000u, 0x78u) |= 3u << 2;  /* CCGR4 CG1: IOMUXC */
    /* ALT5 GPIO: the four mux select pads and its input pad. */
    *reg(0x401f8000u, 0x17cu) = 5u; /* GPIO_B1_00 / GPIO2_IO16 */
    *reg(0x401f8000u, 0x180u) = 5u; /* GPIO_B1_01 / GPIO2_IO17 */
    *reg(0x401f8000u, 0x19cu) = 5u; /* GPIO_B1_08 / GPIO2_IO24 */
    *reg(0x401f8000u, 0x1a0u) = 5u; /* GPIO_B1_09 / GPIO2_IO25 */
    *reg(0x401f8000u, 0x0f4u) = 5u; /* GPIO_AD_B0_14 / GPIO1_IO14 */
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    /* Stock Play RT and Play+ have one input outside the shared mux. Keep its pad
     * control inherited from the loader, as the stock image does. */
    *reg(0x401f8000u, 0x10cu) = 5u; /* GPIO_AD_B1_04 / GPIO1_IO20 */
    *reg(GPIO1, 4u) &= ~(1u << 20);
    direct_level = (*reg(GPIO1, 8u) >> 20) & 1u;
    direct_last_ms = hal_millis();
    direct_events = 0u;
#endif
    *reg(GPIO2, 4u) |= SELECT_MASK;
    *reg(GPIO1, 4u) &= ~(1u << 14);
    for (unsigned i = 0; i < 16u; i++) button_for_code[i] = 0xffu;
    for (unsigned i = 0; i < BUTTON_COUNT; i++) {
        button_for_code[button_codes[i]] = (uint8_t)i;
        last_raw[i] = stable[i] = debounce[i] = 0u;
    }
    hal_knobs_init();
    pending_code = pending_axis = next_axis = 0u;
    next_code = 1u;
    pending_valid = 0u;
    adc_wait_ticks = 0u;
    adc_timeouts = 0u;
    for (unsigned bit = 0; bit < 4u; ++bit) select_mismatches[bit] = 0u;
    settle_lock = 0u;
    last_tick_ms = hal_millis();
    mux_select(0u);
    if (hal_knobs_adc_start(HAL_KNOBS15_ADC_A) == 0) pending_valid = 1u;
    next_axis = 1u;
    scan_ready = 1u;
}

static int sample_button(uint8_t code)
{
    uint8_t channel = button_for_code[code];
    if (channel == 0xffu) return 0;
    uint8_t raw = (*reg(GPIO1, 8u) & (1u << 14)) ? 0u : 1u; /* PSR */
    if (raw == last_raw[channel]) {
        if (debounce[channel] < 3u) debounce[channel]++;
    } else {
        last_raw[channel] = raw;
        debounce[channel] = 0u;
    }
    if (debounce[channel] >= 3u && stable[channel] != raw) {
        stable[channel] = raw;
        hal_input_push(HAL_EV_BUTTON, (uint8_t)(8u + channel), raw);
        return 1;
    }
    return 0;
}

int hal_buttons_mux_poll(void)
{
    if (!scan_ready || settle_lock) return 0;
    uint32_t now = hal_millis();
    if (now == last_tick_ms) return 0;
    last_tick_ms = now;
    mux_check(pending_code);
    if (pending_valid) {
        if (!hal_knobs_adc_ready()) {
            if (++adc_wait_ticks < 3u) return sample_button(pending_code);
            adc_timeouts++;
        }
        hal_knobs15_set_raw(pending_code, pending_axis,
                            hal_knobs_adc_result());
        adc_wait_ticks = 0u;
    }
    int events = sample_button(pending_code);
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    /* Stock polls this distinct, active-high input every ~50 ms. Report
     * edges only; the application decides whether a held key repeats. */
    if ((uint32_t)(now - direct_last_ms) >= 50u) {
        uint8_t raw = (uint8_t)((*reg(GPIO1, 8u) >> 20) & 1u);
        direct_last_ms = now;
        if (raw != direct_level) {
            direct_level = raw;
            hal_input_push(HAL_EV_BUTTON, HAL_BUTTON_DIRECT12_ID, raw);
            direct_events++;
            events++;
        }
    }
#endif
    mux_select(next_code);
    pending_code = next_code;
    pending_axis = next_axis;
    pending_valid = hal_knobs_adc_start(next_axis ? HAL_KNOBS15_ADC_B :
                                       HAL_KNOBS15_ADC_A) == 0;
    next_code = (uint8_t)((next_code + 1u) % MUX_COUNT);
    next_axis ^= 1u;
    return events;
}

const char *hal_buttons_mux_name(int channel)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    if (channel == 12) return "direct12";
#endif
    return (unsigned)channel < BUTTON_COUNT ? button_names[channel] : "?";
}
uint32_t hal_buttons_mux_adc_timeouts(void) { return adc_timeouts; }
uint32_t hal_buttons_mux_select_mismatches(unsigned bit)
{
    return bit < 4u ? select_mismatches[bit] : 0u;
}
uint32_t hal_buttons_mux_direct_events(void)
{
#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
    return direct_events;
#else
    return 0u;
#endif
}

int hal_buttons_mux_settle_read(uint8_t code, int axis,
                                uint16_t *pipelined, uint16_t *settled)
{
    if (!scan_ready || code >= MUX_COUNT || (axis != 0 && axis != 1)) return -1;
    if (pipelined) *pipelined = hal_knobs15_get_raw(code, axis);
    settle_lock = 1u;
    mux_select(code);
    uint32_t start = hal_millis();
    while ((uint32_t)(hal_millis() - start) < 5u) { }
    uint16_t value = hal_knobs_adc(axis ? HAL_KNOBS15_ADC_B :
                                  HAL_KNOBS15_ADC_A);
    if (settled) *settled = value;
    mux_select(0u);
    pending_code = pending_axis = 0u;
    next_code = next_axis = 1u;
    pending_valid = hal_knobs_adc_start(HAL_KNOBS15_ADC_A) == 0;
    adc_wait_ticks = 0u;
    settle_lock = 0u;
    return 0;
}
