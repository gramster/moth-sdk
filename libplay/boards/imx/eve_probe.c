/* SPDX-License-Identifier: MIT */
/* Verify the Play RT/Play+ LPSPI3 display bus after LED clock setup. */
#include "hal_board.h"
#include "hal_clock_imx.h"
#include "hal_eve_bus_imx.h"
#include "hal_display_upload_check.h"
#include "hal_eve_cmd.h"
#include "hal_led_imx.h"
#include "hal_timer.h"
#include "hal_time_imx.h"
#include "hal_ui.h"
#include "play_hal.h"

volatile uint32_t hal_debug_sd[16];

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *info = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = info->id;
    marker[2] = info->app_origin;
    marker[3] = info->ext_ram_base;
    marker[4] = 0u;

    volatile uint32_t *cscmr1 = (volatile uint32_t *)0x400fc01cu;
    volatile uint32_t *pfd528 = (volatile uint32_t *)0x400d8100u;
    *cscmr1 = (*cscmr1 & ~(3u << 29)) | (1u << 29);
    *pfd528 |= 0x800000u;
    if (hal_clock_imx_prepare_semc() != 0u) {
        marker[4] = 0x10u;
        for (;;) { }
    }
    hal_time_imx_init();
    if (hal_time_imx_calibrate_cycles_per_us() == 0u) {
        marker[4] = 0x11u;
        for (;;) { }
    }
    hal_ws2812_init();
    if (hal_led_imx_status() != 0u) {
        marker[4] = 0x20u;
        for (;;) { }
    }
    hal_display_init();
    marker[5] = hal_eve_read_reg(0x302000u); /* REG_ID via public API */
    marker[6] = hal_eve_read_reg(0x302070u); /* configured PCLK */
    if (!hal_display_check() || marker[5] != 0x7cu || marker[6] != 9u) {
        marker[4] = 0x40u;
        for (;;) { }
    }
    hal_eve_bus_imx_write(0x000100u, 0x5a31c7e2u, 4u);
    uint32_t readback = 0u;
    uint32_t crc = 0u;
    if (hal_display_read_ramg(0x100u, &readback, 4u) != 0 ||
        readback != 0x5a31c7e2u ||
        hal_display_crc_ramg_ex(0x100u, 4u, &crc) != 0 ||
        crc != hal_upload_crc32(&readback, 4u)) {
        marker[4] = 0x41u;
        for (;;) { }
    }
    uint32_t ramdl = 0u;
    if (hal_eve_dump_read(HAL_EVE_DUMP_RAMDL_BASE, &ramdl, 4u) != 0 ||
        ramdl != 0x02000000u ||
        hal_eve_dump_read(HAL_EVE_DUMP_RAMG_SIZE - 2u, &ramdl, 4u) != -1) {
        marker[4] = 0x43u;
        for (;;) { }
    }
    if (eve_cmd_begin() != 0) {
        marker[4] = 0x42u;
        for (;;) { }
    }
    eve_cmd_word(0xffffff00u); /* CMD_DLSTART */
    eve_cmd_word(0x02306090u); /* CLEAR_COLOR */
    eve_cmd_word(0x26000007u); /* CLEAR */
    eve_cmd_word(0u);          /* DISPLAY */
    eve_cmd_word(0xffffff01u); /* CMD_SWAP */
    if (eve_cmd_end() != 0 || eve_cmd_wait_idle(50000u) != 0) {
        marker[4] = 0x50u;
        for (;;) { }
    }
    const char *lines[] = { "Moth display" };
    hal_display_lines(lines, 1);
    if (eve_cmdb_wait_idle(50000u) != 0) {
        marker[4] = 0x51u;
        for (;;) { }
    }
    hal_ui_begin(0x112233u);
    if (!hal_ui_dl_active()) {
        marker[4] = 0x52u;
        for (;;) { }
    }
    hal_ui_rect(1, 2, 30, 40, 0xff0000u);
    hal_ui_end();
    if (eve_cmdb_wait_idle(50000u) != 0 || hal_eve_bus_imx_status() != 0u) {
        marker[4] = 0x53u;
        for (;;) { }
    }
    if (hal_display_snapshot() != 0) {
        marker[4] = 0x54u;
        for (;;) { }
    }
    uint64_t deadline = hal_micros() + 100000u;
    while (hal_display_snapshot_state() == HAL_DISPLAY_SNAP_BUSY &&
           hal_micros() < deadline) { }
    uint32_t pixels = 0u;
    marker[7] = hal_display_snapshot_rotate();
    if (hal_display_snapshot_state() != HAL_DISPLAY_SNAP_READY ||
        marker[7] != 6u ||
        hal_display_snapshot_read(0u, &pixels, sizeof pixels) != 0 ||
        hal_display_snapshot_read(HAL_DISPLAY_SNAP_BYTES - 2u,
                                  &pixels, sizeof pixels) != -1) {
        marker[4] = 0x55u;
        for (;;) { }
    }
    marker[4] = 0x45564521u;
    for (;;) { }
}
