/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* TCA8418 keypad driver. The chips share address 0x34 on separate buses.
 * Logical buses 0/2 are K66 I2C0/I2C2 or RT/Plus LPI2C1/LPI2C2.
 * K66 uses PE26/PE27 interrupts; RT/Plus use GPIO2 IRQ83 and a slow
 * recovery poll. */
void hal_keypad_init(void);
int  hal_keypad_poll(void);   /* number of pad events pushed */

typedef struct {
    uint32_t ready;          /* 1 = both chips answered with CFG 0xB9;
                              configured chip still polls if the other fails */
    uint32_t polls;          /* hal_keypad_poll() calls                     */
    uint32_t irqs;           /* keypad GPIO falling edges seen              */
    uint32_t events;         /* valid pad events pushed                     */
    uint32_t errors;         /* I2C transactions that failed                */
    uint32_t recoveries;     /* bus recoveries performed by hal_i2c.c       */
    uint32_t deadline_hits;  /* polls stopped by the per-pass time budget   */
    uint32_t last_error;     /* hal_debug_i2c[2] at the last error; on M7:
                              TXCOUNT [31:28], bus [27:24],
                              MSR [23:8], step [7:0]                     */
    uint32_t last_poll_us;   /* duration of the last poll                   */
    uint32_t max_poll_us;    /* worst poll duration                         */
    uint32_t int_state;      /* K66: GPIOE bits 26/27; i.MX: GPIO2 20/30/31 */
    uint32_t cfg[2];         /* CFG readback per chip (0xB9 expected)       */
} hal_keypad_status_t;

void hal_keypad_get_status(hal_keypad_status_t *out);
void hal_keypad_clear_status(void);

/* PORTE IRQ63 vector target (startup.c).  Only sets the pending flag. */
void hal_porte_handler(void);
