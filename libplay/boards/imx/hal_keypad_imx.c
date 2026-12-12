/* SPDX-License-Identifier: MIT */
/* Play RT and Play+ TCA8418 input using the shared pad map and SDK queue. */
#include "play_hal.h"
#include "hal_debug.h"
#include "hal_i2c.h"
#include "hal_keypad.h"
#include "hal_keypad_map.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this driver"
#endif

#define TCA_ADDR 0x34u
#define MAX_EVENTS_PER_POLL 16u

static hal_keypad_status_t status;
static uint32_t last_poll_ms;
extern void hal_keypad_reset_imx(void);

static int configure(uint8_t bus, uint8_t chip)
{
    static const uint8_t regs[] = { 0x1du, 0x1eu, 0x1fu, 0x01u, 0x02u };
    static const uint8_t vals[] = { 0xffu, 0xffu, 0x03u, 0xb9u, 0x0fu };
    for (unsigned attempt = 0; attempt < 3u; ++attempt) {
        unsigned i;
        for (i = 0; i < sizeof regs; ++i)
            if (hal_i2c_write_reg(bus, TCA_ADDR, regs[i], vals[i]) != 0)
                break;
        uint8_t cfg = 0;
        if (i == sizeof regs &&
            hal_i2c_read_reg(bus, TCA_ADDR, 0x01u, &cfg) == 0) {
            status.cfg[chip] = cfg;
            if (cfg == 0xb9u) return 0;
        }
    }
    status.errors++;
    status.last_error = hal_debug_i2c[2];
    return -1;
}

void hal_keypad_init(void)
{
    hal_i2c_init();
    hal_keypad_reset_imx();
    status.ready = 0;
    status.cfg[0] = status.cfg[1] = 0;
    int left = configure(0u, 0u);
    int right = configure(2u, 1u);
    if (left == 0 && right == 0)
        status.ready = 1;
    last_poll_ms = hal_millis() - (status.ready ? 1u : 20u);
}

int hal_keypad_poll(void)
{
    status.polls++;
    /* The two chips have separate I2C buses. A failed initialization on one
     * must not suppress events from the chip that did configure. `ready`
     * retains its public meaning: both chips configured successfully. */
    if (status.cfg[0] != 0xb9u && status.cfg[1] != 0xb9u) return 0;
    uint32_t now = hal_millis();
    /* A partial bring-up is a diagnostic/degraded mode. Keep the working
     * chip usable without saturating the main loop with I2C transactions
     * while the other bus is unavailable. Its FIFO retains key edges. */
    uint32_t interval_ms = status.ready ? 1u : 20u;
    if ((uint32_t)(now - last_poll_ms) < interval_ms) return 0;
    last_poll_ms = now;

    int pushed = 0;
    for (uint8_t chip = 0; chip < 2u; ++chip) {
        if (status.cfg[chip] != 0xb9u) continue;
        uint8_t bus = chip ? 2u : 0u;
        uint8_t count = 0;
        if (hal_i2c_read_reg(bus, TCA_ADDR, 0x03u, &count) != 0)
            goto bus_error;
        count &= 0x0fu;
        if (count > MAX_EVENTS_PER_POLL) count = MAX_EVENTS_PER_POLL;
        for (uint8_t i = 0; i < count; ++i) {
            uint8_t raw = 0;
            if (hal_i2c_read_reg(bus, TCA_ADDR, 0x04u, &raw) != 0)
                goto bus_error;
            uint16_t pad = 0;
            uint8_t pressed = raw >> 7;
            if (hal_keypad_decode(chip, raw & 0x7fu, pressed, &pad)) {
                hal_input_push(HAL_EV_PAD, (uint8_t)pad, pressed);
                pushed++;
                status.events++;
            }
        }
        if (hal_i2c_write_reg(bus, TCA_ADDR, 0x02u, 0x0fu) != 0)
            goto bus_error;
    }
    status.recoveries = hal_debug_i2c[1];
    return pushed;

bus_error:
    status.errors++;
    status.last_error = hal_debug_i2c[2];
    status.recoveries = hal_debug_i2c[1];
    return pushed;
}

void hal_keypad_get_status(hal_keypad_status_t *out)
{
    if (!out) return;
    *out = status;
    out->recoveries = hal_debug_i2c[1];
}

void hal_keypad_clear_status(void)
{
    uint32_t ready = status.ready;
    uint32_t cfg0 = status.cfg[0], cfg1 = status.cfg[1];
    status.polls = status.irqs = status.events = status.errors = 0;
    status.recoveries = status.deadline_hits = status.last_error = 0;
    status.last_poll_us = status.max_poll_us = status.int_state = 0;
    status.ready = ready;
    status.cfg[0] = cfg0;
    status.cfg[1] = cfg1;
}

/* RT/Play+ keypad polling does not use the K66 PORTE interrupt. */
void hal_porte_handler(void) { }
