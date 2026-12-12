/* SPDX-License-Identifier: MIT */
/* Play RT/Play+ main encoder: XBAR11/17 feed ENC1 phase A/B. */
#include "hal_encoder.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select an i.MX Play board for this driver"
#endif

#define ENC_BASE 0x403c8000u
static uint32_t previous_position;
static int32_t pending_pulses;
static int32_t click_count;
static int direction;

static volatile uint32_t *reg32(uint32_t address)
{
    return (volatile uint32_t *)(uintptr_t)address;
}

static volatile uint16_t *enc16(uint32_t offset)
{
    return (volatile uint16_t *)(uintptr_t)(ENC_BASE + offset);
}

static uint32_t position(void)
{
    uint32_t hi = *enc16(0x0eu); /* UPOS latches the low half. */
    return (hi << 16) | *enc16(0x14u); /* LPOSH */
}

void hal_encoder_reset(void)
{
    *enc16(0x16u) = 0u; /* UINIT */
    *enc16(0x18u) = 0u; /* LINIT */
    *enc16(0x00u) = 0x0800u; /* CTRL.SWIP */
    previous_position = position();
    pending_pulses = 0;
    click_count = 0;
    direction = 0;
}

void hal_encoder_init(void)
{
    *reg32(0x400fc068u) |= 3u << 30; /* GPIO2 clock */
    *reg32(0x400fc070u) |= 3u << 22; /* XBARA1 clock */
    *reg32(0x400fc078u) |= 3u << 24; /* ENC1 clock */
    /* XBAR17 is the signal on GPIO_B1_03, not GPIO2_IO17. The latter drives
     * the control mux's high select bit and must remain an output. */
    *reg32(0x401bc004u) &= ~(1u << 11);
    *reg32(0x401f8170u) = 0x11u; /* B0_13, XBAR11, input enabled */
    *reg32(0x401f8188u) = 0x11u; /* B1_03, XBAR17, input enabled */
    *reg32(0x401f862cu) = 3u;    /* XBAR17 daisy */
    *reg32(0x401f8360u) = 0xb0u;
    *reg32(0x401f8378u) = 0xb0u;
    *reg32(0x400ac018u) &= ~((1u << 23) | (1u << 29));
    /* XBARA outputs 66/67 select inputs 11/17 respectively. */
    *(volatile uint16_t *)(uintptr_t)(0x403bc000u + 66u) = 0x110bu;
    *enc16(0x00u) = 0u; /* phase count mode, normal direction */
    *enc16(0x02u) = 0u; /* input filter off */
    *enc16(0x1eu) = 0u; /* CTRL2 defaults */
    *enc16(0x24u) = 0xffffu; /* compare value */
    *enc16(0x26u) = 0xffffu;
    hal_encoder_reset();
}

int hal_encoder_poll(void)
{
    uint32_t now = position();
    pending_pulses += (int32_t)(now - previous_position);
    previous_position = now;
    if (pending_pulses >= 4) {
        pending_pulses -= 4;
        click_count++;
        direction = 1;
        return 1;
    }
    if (pending_pulses <= -4) {
        pending_pulses += 4;
        click_count--;
        direction = -1;
        return -1;
    }
    return 0;
}

int hal_encoder_detents(void) { return (int)click_count; }
int hal_encoder_direction(void) { return direction; }
uint16_t hal_encoder_raw(int axis)
{
    /* ENC1 routes the quadrature phases internally; expose the raw count. */
    if (axis == 0) return (uint16_t)previous_position;
    if (axis == 1) return (uint16_t)(previous_position >> 16);
    return 0;
}
