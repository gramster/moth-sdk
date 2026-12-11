/* A Cortex-M7 board must never accept the K66 firmware update path. */
#include "hal_fw_update.h"
#include <assert.h>

int main(void)
{
    uint32_t stage = 0;
    hal_fw_image_info_t info;
    assert(hal_fw_update_available() == 0);
    assert(hal_fw_update_stage_bytes() == 0);
    assert(hal_fw_update_extension() == 0);
    assert(hal_fw_update_stage_begin(&stage, sizeof stage) ==
           HAL_FW_ERR_UNSUPPORTED);
    assert(hal_fw_update_stage_feed((const uint8_t *)&stage,
                                    sizeof stage) == HAL_FW_ERR_UNSUPPORTED);
    assert(hal_fw_update_stage_finish(&info) == HAL_FW_ERR_UNSUPPORTED);
    assert(hal_fw_update_install_staged() == -1);
    return 0;
}
