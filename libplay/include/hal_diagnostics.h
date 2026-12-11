#ifndef LIBPLAY_HAL_DIAGNOSTICS_H
#define LIBPLAY_HAL_DIAGNOSTICS_H

#include <stdint.h>

/* Persistent diagnostics for applications that need boot and fault records.
 * The SDK owns the board-specific retention address and reset registers. */
void hal_diag_stage_set(uint32_t stage);
uint32_t hal_diag_stage_get(void);
uint16_t hal_diag_reset_status(void);
void hal_diag_take_fault_record(uint32_t record[12], uint32_t marker);
__attribute__((noreturn)) void hal_diag_fault_reset(const uint32_t *frame,
                                                     uint32_t marker);
__attribute__((noreturn)) void hal_diag_stall_reset(const uint32_t *frame,
                                                     uint32_t heartbeat,
                                                     uint32_t marker);

#endif
