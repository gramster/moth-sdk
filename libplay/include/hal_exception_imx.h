/* SPDX-License-Identifier: MIT */
#pragma once

/* Copy the flash vector table into DTCM and select it in VTOR. This happens
 * automatically on the first hal_set_exception_handler() call. */
void hal_exception_imx_init(void);

/* Install a peripheral IRQ in the same writable vector table. */
int hal_irq_imx_set_handler(unsigned irq, void (*handler)(void));
