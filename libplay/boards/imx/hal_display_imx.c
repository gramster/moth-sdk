/* SPDX-License-Identifier: MIT */
/* Play RT/Play+ FT81x display backend. Panel and transport details stay in
 * the SDK; apps use the same display and command APIs as on the K66 Play. */
#include "play_hal.h"
#include "hal_display_upload_check.h"
#include "hal_eve_bus_imx.h"
#include "hal_eve_cmd.h"
#include "hal_timer.h"
#include <stdint.h>

#if !defined(LIBPLAY_BOARD_RT) && !defined(LIBPLAY_BOARD_PLUS)
#error "Select Play RT or Play+ for this display backend"
#endif

volatile uint32_t hal_eve_id;
volatile uint32_t hal_debug_video[16];
volatile uint32_t hal_display_recoveries;
volatile uint32_t hal_display_failures;
volatile uint32_t hal_display_bad_probes;
volatile uint32_t hal_display_upload_retries;
volatile uint32_t hal_display_upload_failures;
volatile uint32_t hal_eve_busy;
static int display_ready;
static uint8_t snapshot_state;
static uint8_t snapshot_rotate;

_Static_assert(HAL_DISPLAY_SNAP_ADDR >= 0x000a4000u,
               "snapshot must not overlap board fonts");
_Static_assert(HAL_DISPLAY_SNAP_ADDR + HAL_DISPLAY_SNAP_BYTES <= 0x00100000u,
               "snapshot must fit in EVE RAM_G");

static uint32_t irq_lock(void)
{
    uint32_t old;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(old) :: "memory");
    return old;
}

static void irq_unlock(uint32_t old)
{
    __asm volatile("msr primask, %0" :: "r"(old) : "memory");
}

void hal_eve_busy_enter(void)
{
    uint32_t old = irq_lock();
    hal_eve_busy++;
    irq_unlock(old);
}

void hal_eve_busy_leave(void)
{
    uint32_t old = irq_lock();
    if (hal_eve_busy) hal_eve_busy--;
    irq_unlock(old);
}

uint8_t hal_spi2_xfer(uint8_t value)
{
    return hal_eve_bus_imx_xfer(value);
}

uint32_t hal_eve_read_reg(uint32_t address)
{
    uint8_t bytes[4];
    hal_eve_busy_enter();
    hal_eve_bus_imx_cs_low();
    (void)hal_spi2_xfer((uint8_t)(address >> 16) & 0x3fu);
    (void)hal_spi2_xfer((uint8_t)(address >> 8));
    (void)hal_spi2_xfer((uint8_t)address);
    (void)hal_spi2_xfer(0u);
    for (unsigned i = 0; i < 4; i++) bytes[i] = hal_spi2_xfer(0u);
    hal_eve_bus_imx_cs_high();
    hal_eve_busy_leave();
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static int bringup(void)
{
    if (hal_eve_bus_imx_init() != 0u) return -1;
    hal_eve_bus_imx_power_cycle();
    hal_eve_bus_imx_host_command(0u);
    uint32_t id = 0u;
    for (unsigned i = 0; i < 1000; i++) {
        id = hal_eve_read_reg(0x302000u);
        if ((id & 0xffu) == 0x7cu) break;
    }
    hal_eve_id = id;
    if ((id & 0xffu) != 0x7cu || hal_eve_bus_imx_status() != 0u)
        return -1;
    unsigned reset_polls = 0u;
    for (; reset_polls < 1000; reset_polls++)
        if ((hal_eve_read_reg(0x302020u) & 1u) == 0u) break;
    if (reset_polls == 1000u) return -1;

    hal_eve_bus_imx_write(0x302070u, 0u, 1u); /* PCLK off during setup */
    hal_eve_bus_imx_write(0x3020d4u, 0u, 1u);
    hal_eve_bus_imx_write(0x30209cu, hal_eve_read_reg(0x30209cu) | 0x8000u, 2u);
    hal_eve_bus_imx_write(0x302098u, hal_eve_read_reg(0x302098u) | 0x8000u, 2u);
    static const struct { uint32_t reg; uint16_t value; } timing[] = {
        {0x302034u, 240}, {0x30202cu, 280}, {0x302030u, 30},
        {0x302038u, 0}, {0x30203cu, 10}, {0x302048u, 320},
        {0x302040u, 328}, {0x302044u, 4}, {0x30204cu, 0},
        {0x302050u, 4}, {0x302064u, 2}, {0x30206cu, 0},
        {0x302068u, 0}, {0x302058u, 6}, {0x302060u, 1},
        {0x30205cu, 0}, {0x302118u, 0x4b0}, {0x302080u, 0},
        {0x302084u, 0}, {0x302088u, 0x6000},
    };
    for (unsigned i = 0; i < sizeof timing / sizeof timing[0]; i++)
        hal_eve_bus_imx_write(timing[i].reg, timing[i].value, 2u);
    hal_eve_bus_imx_write(0x300000u, 0x02000000u, 4u);
    hal_eve_bus_imx_write(0x300004u, 0x26000007u, 4u);
    hal_eve_bus_imx_write(0x300008u, 0u, 4u);
    hal_eve_bus_imx_write(0x302054u, 2u, 1u);
    hal_eve_bus_imx_write(0x302070u, 9u, 1u);
    hal_eve_bus_imx_write(0x3020d0u, 9000u, 2u);
    for (uint32_t duty = 0; duty <= 128u; duty++) {
        hal_eve_bus_imx_write(0x3020d4u, duty, 1u);
        for (volatile unsigned delay = 0; delay < 2000u; delay++) { }
    }
    hal_debug_video[0] = hal_eve_read_reg(0x302070u);
    hal_debug_video[1] = hal_eve_read_reg(0x30205cu);
    hal_debug_video[2] = hal_eve_read_reg(0x302064u);
    hal_debug_video[3] = hal_eve_read_reg(0x302058u);
    return hal_eve_bus_imx_status() == 0u ? 0 : -1;
}

void hal_display_init(void)
{
    if (display_ready) return;
    display_ready = bringup() == 0;
    snapshot_state = HAL_DISPLAY_SNAP_IDLE;
}

int hal_display_check(void)
{
    if (!display_ready) return 0;
    hal_eve_id = hal_eve_read_reg(0x302000u);
    if ((hal_eve_id & 0xffu) == 0x7cu && hal_eve_bus_imx_status() == 0u)
        return 1;
    hal_display_bad_probes++;
    return 0;
}

int hal_display_probe(void) { return hal_display_check(); }

int hal_display_recover(void)
{
    if (hal_display_check()) return 0;
    eve_cmd_reset();
    display_ready = 0;
    snapshot_state = HAL_DISPLAY_SNAP_IDLE;
    if (bringup() == 0) {
        display_ready = 1;
        hal_display_recoveries++;
        return 0;
    }
    hal_display_failures++;
    return -1;
}

int hal_display_read_ramg(uint32_t address, void *data, uint32_t len)
{
    if (!display_ready || !data || !len || address >= 0x100000u ||
        len > 0x100000u - address) return -1;
    uint32_t previous = hal_spi2_timeouts;
    uint8_t *out = (uint8_t *)data;
    hal_eve_busy_enter();
    hal_eve_bus_imx_cs_low();
    (void)hal_spi2_xfer((uint8_t)(address >> 16));
    (void)hal_spi2_xfer((uint8_t)(address >> 8));
    (void)hal_spi2_xfer((uint8_t)address);
    (void)hal_spi2_xfer(0u);
    for (uint32_t i = 0; i < len; i++) out[i] = hal_spi2_xfer(0u);
    hal_eve_bus_imx_cs_high();
    hal_eve_busy_leave();
    return previous == hal_spi2_timeouts && hal_eve_bus_imx_status() == 0u ? 0 : -1;
}

/* General EVE dump read, including RAM_DL and the register window. */
int hal_eve_dump_read(uint32_t address, void *data, uint32_t len)
{
    if (!display_ready || !data || !len) return -1;
    if (hal_eve_busy) return 1;
    if (address < HAL_EVE_DUMP_RAMG_SIZE) {
        if (len > HAL_EVE_DUMP_RAMG_SIZE - address) return -1;
    } else if (address >= HAL_EVE_DUMP_RAMDL_BASE &&
               address < HAL_EVE_DUMP_RAMDL_BASE + HAL_EVE_DUMP_RAMDL_SIZE) {
        if (len > HAL_EVE_DUMP_RAMDL_BASE + HAL_EVE_DUMP_RAMDL_SIZE - address)
            return -1;
    } else if (address >= HAL_EVE_DUMP_REG_BASE &&
               address < HAL_EVE_DUMP_REG_BASE + HAL_EVE_DUMP_REG_SIZE) {
        if (len > HAL_EVE_DUMP_REG_BASE + HAL_EVE_DUMP_REG_SIZE - address)
            return -1;
        uint8_t *out = (uint8_t *)data;
        for (uint32_t off = 0; off < len; off += 4u) {
            uint32_t value = hal_eve_read_reg(address + off);
            uint32_t count = len - off < 4u ? len - off : 4u;
            for (uint32_t i = 0; i < count; i++)
                out[off + i] = (uint8_t)(value >> (8u * i));
        }
        return hal_eve_bus_imx_status() == 0u ? 0 : -1;
    } else {
        return -1;
    }

    uint32_t previous = hal_spi2_timeouts;
    uint8_t *out = (uint8_t *)data;
    hal_eve_busy_enter();
    hal_eve_bus_imx_cs_low();
    (void)hal_spi2_xfer((uint8_t)(address >> 16));
    (void)hal_spi2_xfer((uint8_t)(address >> 8));
    (void)hal_spi2_xfer((uint8_t)address);
    (void)hal_spi2_xfer(0u);
    for (uint32_t i = 0; i < len; i++) out[i] = hal_spi2_xfer(0u);
    hal_eve_bus_imx_cs_high();
    hal_eve_busy_leave();
    return previous == hal_spi2_timeouts && hal_eve_bus_imx_status() == 0u ? 0 : -1;
}

int hal_display_snapshot(void)
{
    if (!display_ready) return -1;
    if (snapshot_state == HAL_DISPLAY_SNAP_BUSY || hal_eve_busy) return 1;
    snapshot_rotate = (uint8_t)(hal_eve_read_reg(0x302058u) & 7u);
    if (hal_eve_bus_imx_status() != 0u) return -1;
    if (eve_cmdb_begin() != 0) return 1;
    eve_cmdb_word(0xffffff1fu); /* CMD_SNAPSHOT */
    eve_cmdb_word(HAL_DISPLAY_SNAP_ADDR);
    if (eve_cmdb_end() != 0) {
        snapshot_state = HAL_DISPLAY_SNAP_ERROR;
        return -1;
    }
    snapshot_state = HAL_DISPLAY_SNAP_BUSY;
    return 0;
}

int hal_display_snapshot_state(void)
{
    if (snapshot_state != HAL_DISPLAY_SNAP_BUSY || hal_eve_busy)
        return snapshot_state;
    int idle = eve_cmd_idle();
    if (idle < 0) snapshot_state = HAL_DISPLAY_SNAP_ERROR;
    else if (idle == 1) snapshot_state = HAL_DISPLAY_SNAP_READY;
    return snapshot_state;
}

uint8_t hal_display_snapshot_rotate(void)
{
    return snapshot_rotate;
}

int hal_display_snapshot_read(uint32_t off, void *buf, uint32_t len)
{
    if (snapshot_state != HAL_DISPLAY_SNAP_READY || !buf ||
        off > HAL_DISPLAY_SNAP_BYTES || len > HAL_DISPLAY_SNAP_BYTES - off)
        return -1;
    if (!len) return 0;
    if (hal_eve_busy) return 1;
    return hal_display_read_ramg(HAL_DISPLAY_SNAP_ADDR + off, buf, len);
}

int hal_display_crc_ramg_ex(uint32_t address, uint32_t len, uint32_t *crc)
{
    if (!crc || !len || address >= 0x100000u || len > 0x100000u - address)
        return -1;
    uint8_t buf[128];
    uint32_t value = 0xffffffffu;
    for (uint32_t off = 0; off < len; off += sizeof buf) {
        uint32_t count = len - off;
        if (count > sizeof buf) count = sizeof buf;
        if (hal_display_read_ramg(address + off, buf, count) != 0) return -1;
        value = hal_upload_crc32_update(value, buf, count);
    }
    *crc = ~value;
    return 0;
}

uint32_t hal_display_crc_ramg(uint32_t address, uint32_t len)
{
    uint32_t crc;
    return hal_display_crc_ramg_ex(address, len, &crc) == 0 ? crc : 0xffffffffu;
}

int hal_display_bus_recover(void)
{
    hal_eve_bus_imx_cs_high();
    uint32_t start = (uint32_t)hal_micros();
    while ((uint32_t)hal_micros() - start < 2u) { }
    return hal_eve_bus_imx_status() == 0u ? 0 : -1;
}

static void text_line(int x, int y, const char *text)
{
    if (!text) return;
    eve_cmdb_word(0xffffff0cu); /* CMD_TEXT */
    eve_cmdb_word((uint16_t)x | ((uint32_t)(uint16_t)y << 16));
    eve_cmdb_word(20u); /* ROM font */
    eve_cmdb_str(text);
}

static int page_begin(uint32_t rgb)
{
    if (eve_cmdb_begin() != 0) return -1;
    eve_cmdb_word(0xffffff00u);
    eve_cmdb_word(0x02000000u | (rgb & 0xffffffu));
    eve_cmdb_word(0x26000007u);
    eve_cmdb_word(0x04ffffffu);
    return 0;
}

static void page_end(void)
{
    eve_cmdb_word(0u);
    eve_cmdb_word(0xffffff01u);
    (void)eve_cmdb_end();
}

void hal_display_lines_bg(const char *lines[], int n, uint32_t rgb)
{
    if (!lines || n <= 0) return;
    if (n > 10) n = 10;
    if (!display_ready) hal_display_init();
    if (!display_ready || (!hal_display_check() && hal_display_recover() != 0)) return;
    if (page_begin(rgb) != 0) return;
    for (int i = 0; i < n; i++) text_line(8, 6 + i * 26, lines[i]);
    page_end();
}

void hal_display_lines(const char *lines[], int n)
{
    hal_display_lines_bg(lines, n, 0u);
}

void hal_display_message(const char *a, const char *b, const char *c, const char *d)
{
    const char *lines[] = {a, b, c, d};
    hal_display_lines_bg(lines, 4, 0x101820u);
}
