/* SPDX-License-Identifier: MIT */
/* Play RT and Play+ TCA8418 input using the shared pad map and SDK queue. */
#include "play_hal.h"
#include "hal_debug.h"
#include "hal_i2c.h"
#include "hal_keypad.h"
#include "hal_keypad_map.h"
#include "hal_timer.h"

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this driver"
#endif

#define TCA_ADDR 0x34u
#define MAX_EVENTS_PER_POLL 16u
#define KEYPAD_POLL_BUDGET_US 1500u
#define KEYPAD_RECOVERY_POLL_MS 20u
#define KEYPAD_IDLE_CLEAR_MS 32u

static hal_keypad_status_t status;
static uint32_t last_retry_ms;
static uint32_t last_idle_clear_ms[2];
static hal_deadline_t recovery_deadline;
static uint8_t next_chip;
static uint8_t next_retry_chip;
static uint8_t drain_pending, clear_pending; /* one bit per TCA */
static uint8_t passes_left;
static uint32_t irq_count_baseline;
extern void hal_keypad_reset_imx(void);
extern void hal_keypad_irq_init_imx(void);
extern uint32_t hal_keypad_irq_take_imx(void);
extern uint32_t hal_keypad_irq_count_imx(void);

static int configure(uint8_t bus, uint8_t chip,
                     const hal_deadline_t *budget)
{
    static const uint8_t regs[] = { 0x1du, 0x1eu, 0x1fu, 0x01u, 0x02u };
    static const uint8_t vals[] = { 0xffu, 0xffu, 0x03u, 0xb9u, 0x0fu };
    for (unsigned attempt = 0; attempt < 3u; ++attempt) {
        unsigned i;
        for (i = 0; i < sizeof regs; ++i) {
            if (budget && hal_deadline_expired(budget)) goto failed;
            if (hal_i2c_write_reg(bus, TCA_ADDR, regs[i], vals[i]) != 0)
                break;
        }
        uint8_t cfg = 0;
        if (budget && hal_deadline_expired(budget)) goto failed;
        if (i == sizeof regs &&
            hal_i2c_read_reg(bus, TCA_ADDR, 0x01u, &cfg) == 0) {
            status.cfg[chip] = cfg;
            if (cfg == 0xb9u) return 0;
        }
    }
failed:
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
    int left = configure(0u, 0u, 0);
    int right = configure(2u, 1u, 0);
    if (left == 0 && right == 0)
        status.ready = 1;
    hal_keypad_irq_init_imx();
    last_retry_ms = hal_millis();
    hal_deadline_start(&recovery_deadline, 0u); /* First poll drains startup FIFO. */
    last_idle_clear_ms[0] = last_idle_clear_ms[1] = last_retry_ms;
    next_chip = 0u;
    next_retry_chip = 0u;
    drain_pending = clear_pending = 0u;
    irq_count_baseline = 0u;
}

int hal_keypad_poll(void)
{
    status.polls++;
    uint32_t irq_flags = hal_keypad_irq_take_imx();
    if (irq_flags) {
        drain_pending = clear_pending = 3u;
        status.int_state = ((irq_flags >> 20) & 1u) |
                           ((irq_flags >> 29) & 6u);
    }
    /* Most main-loop calls have no key edge. DWT makes this check a single
     * counter read, avoiding hal_millis() and its IRQ-masked 64-bit divide. */
    if (!drain_pending) {
        if (!hal_deadline_expired(&recovery_deadline)) {
            return 0;
        }
        drain_pending = 3u;
        passes_left = 4u;
    }
    if (irq_flags) passes_left = 4u;
    hal_deadline_start(&recovery_deadline, KEYPAD_RECOVERY_POLL_MS * 1000u);
    uint32_t now = hal_millis();
    hal_deadline_t budget;
    hal_deadline_start(&budget, KEYPAD_POLL_BUDGET_US);
    /* Startup can catch a keypad before its supply is stable. Retry only
     * missing chips from the foreground poll; do not reset a working chip
     * or reinitialize the shared I2C bus used by the audio codec. */
    if ((status.cfg[0] != 0xb9u || status.cfg[1] != 0xb9u) &&
        (uint32_t)(now - last_retry_ms) >= 1000u) {
        last_retry_ms = now;
        uint8_t first = next_retry_chip;
        next_retry_chip ^= 1u;
        for (uint8_t pass = 0u; pass < 2u; ++pass) {
            uint8_t chip = (uint8_t)((first + pass) & 1u);
            if (hal_deadline_expired(&budget)) break;
            if (status.cfg[chip] != 0xb9u)
                (void)configure(chip ? 2u : 0u, chip, &budget);
        }
        status.ready = (status.cfg[0] == 0xb9u &&
                        status.cfg[1] == 0xb9u) ? 1u : 0u;
    }
    /* The two chips have separate I2C buses. A failed initialization on one
     * must not suppress events from the chip that did configure. `ready`
     * retains its public meaning: both chips configured successfully. */
    if (status.cfg[0] != 0xb9u && status.cfg[1] != 0xb9u) {
        drain_pending = 0u;
        if (hal_deadline_expired(&budget)) status.deadline_hits++;
        return 0;
    }
    /* Stock GPIO2 IRQ83 wakes both TCA drains. The slow deadline recovers a
     * missed edge or a keypad that was already asserting INT when armed. */
    int pushed = 0;
    uint8_t first_chip = next_chip;
    next_chip ^= 1u;
    for (uint8_t pass = 0; pass < 2u; ++pass) {
        uint8_t chip = (uint8_t)((first_chip + pass) & 1u);
        uint8_t bit = (uint8_t)(1u << chip);
        if (!(drain_pending & bit)) continue;
        if (status.cfg[chip] != 0xb9u) {
            drain_pending &= ~bit;
            continue;
        }
        if (hal_deadline_expired(&budget)) goto budget_done;
        uint8_t bus = chip ? 2u : 0u;
        uint8_t count = 0;
        if (hal_i2c_read_reg(bus, TCA_ADDR, 0x03u, &count) != 0)
            goto bus_error;
        count &= 0x0fu;
        if (count) clear_pending |= bit;
        if (count > MAX_EVENTS_PER_POLL) count = MAX_EVENTS_PER_POLL;
        for (uint8_t i = 0; i < count; ++i) {
            if (hal_deadline_expired(&budget)) goto budget_done;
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
        if (hal_deadline_expired(&budget)) goto budget_done;
        /* There is no interrupt to acknowledge during an empty idle poll.
         * Still clear sticky status periodically so an overflow or other
         * non-FIFO condition cannot hold the TCA interrupt line forever. */
        if ((clear_pending & bit) ||
            (uint32_t)(now - last_idle_clear_ms[chip]) >= KEYPAD_IDLE_CLEAR_MS) {
            if (hal_i2c_write_reg(bus, TCA_ADDR, 0x02u, 0x0fu) != 0)
                goto bus_error;
            last_idle_clear_ms[chip] = now;
            clear_pending &= ~bit;
        }
        drain_pending &= ~bit;
        continue;

bus_error:
        /* Wait for recovery or a new edge on this chip. The independent
         * bus may still have a queued event from the same wakeup. */
        drain_pending &= ~bit;
        status.errors++;
        status.last_error = hal_debug_i2c[2];
    }
    goto poll_done;

budget_done:
    status.deadline_hits++;
    /* A preempted count read can exhaust a whole pass without popping
     * any events. Yield to the recovery timer after repeated misses. */
    if (passes_left && --passes_left == 0u) drain_pending = 0u;
poll_done:
    status.recoveries = hal_debug_i2c[1];
    return pushed;
}

void hal_keypad_get_status(hal_keypad_status_t *out)
{
    if (!out) return;
    *out = status;
    out->irqs = hal_keypad_irq_count_imx() - irq_count_baseline;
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
    irq_count_baseline = hal_keypad_irq_count_imx();
}

/* RT/Play+ keypad polling does not use the K66 PORTE interrupt. */
void hal_porte_handler(void) { }
