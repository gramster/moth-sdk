/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* Play RT/Play+ LPSPI3 transport for the FT81x display. The bus is byte
 * oriented; transactions must bracket their data with CS low/high. */
uint32_t hal_eve_bus_imx_init(void);
void hal_eve_bus_imx_fast_mode(void);
void hal_eve_bus_imx_power_cycle(void);
uint8_t hal_eve_bus_imx_xfer(uint8_t value);
void hal_eve_bus_imx_cs_low(void);
void hal_eve_bus_imx_cs_high(void);
void hal_eve_bus_imx_host_command(uint8_t command);
uint8_t hal_eve_bus_imx_read8(uint32_t address);
void hal_eve_bus_imx_write(uint32_t address, uint32_t value, unsigned bytes);
uint32_t hal_eve_bus_imx_status(void);
