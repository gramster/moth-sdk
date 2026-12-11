#ifndef LIBPLAY_HAL_DIAGNOSTICS_H
#define LIBPLAY_HAL_DIAGNOSTICS_H

#include <stdint.h>

/* K66 persistent diagnostics for application soak builds. The M7 boards have
 * a different boot/fault record contract which is not exposed by this API. */
#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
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

#endif
