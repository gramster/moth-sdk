/* MK66 retention record and fault diagnostics for application soak builds. */
#include "hal_diagnostics.h"
#include "mk66_regs.h"

#define BOOT_RECORD ((volatile uint32_t *)0x1FFF7FF0u)

void hal_diag_stage_set(uint32_t stage)
{
    BOOT_RECORD[11] = stage;
}

uint32_t hal_diag_stage_get(void)
{
    return BOOT_RECORD[11];
}

uint16_t hal_diag_reset_status(void)
{
    return (uint16_t)(((uint16_t)RCM->RCM_SRS1 << 8) | RCM->RCM_SRS0);
}

void hal_diag_take_fault_record(uint32_t record[12], uint32_t marker)
{
    uint32_t i;
    record[11] = BOOT_RECORD[11];
    if (BOOT_RECORD[7] == marker) {
        for (i = 1u; i < 12u; i++) record[i] = BOOT_RECORD[i];
        record[0] = 1u;
    }
    for (i = 1u; i < 12u; i++) BOOT_RECORD[i] = 0u;
}

static __attribute__((noreturn)) void reset(void)
{
    SystemControl->SCB_AIRCR = 0x05FA0004u;
    for (;;) { }
}

void hal_diag_fault_reset(const uint32_t *frame, uint32_t marker)
{
    BOOT_RECORD[1] = SystemControl->SCB_CFSR;
    BOOT_RECORD[2] = SystemControl->SCB_HFSR;
    BOOT_RECORD[3] = frame[6];
    BOOT_RECORD[4] = frame[5];
    BOOT_RECORD[5] = frame[7];
    BOOT_RECORD[8] = SystemControl->SCB_BFAR;
    BOOT_RECORD[9] = SystemControl->SCB_MMFAR;
    BOOT_RECORD[10] = (uint32_t)frame;
    BOOT_RECORD[7] = marker;
    reset();
}

void hal_diag_stall_reset(const uint32_t *frame, uint32_t heartbeat,
                          uint32_t marker)
{
    BOOT_RECORD[1] = 0x57A11u;
    BOOT_RECORD[2] = heartbeat;
    BOOT_RECORD[3] = frame[6];
    BOOT_RECORD[4] = frame[5];
    BOOT_RECORD[5] = frame[7];
    BOOT_RECORD[8] = 0u;
    BOOT_RECORD[9] = 0u;
    BOOT_RECORD[10] = (uint32_t)frame;
    BOOT_RECORD[7] = marker;
    reset();
}
