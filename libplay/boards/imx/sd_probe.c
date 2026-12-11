/* SPDX-License-Identifier: MIT */
/* Public SD block API over USDHC1 on Play RT and Play+. */
#include "hal_board.h"
#include "hal_clock_imx.h"
#include "hal_time_imx.h"
#include "hal_timer.h"
#include "play_hal.h"

static uint8_t block[512];
static uint8_t blocks[1536];
extern volatile uint32_t hal_sd_multi_use_acmd23, hal_sd_multi_use_ac12;

int main(void)
{
    volatile uint32_t *marker = (volatile uint32_t *)0x20000000u;
    const hal_board_info_t *board = hal_board_info();
    marker[0] = 0x4d4f5448u;
    marker[1] = board->id;
    marker[2] = board->app_origin;
    marker[3] = board->ext_ram_base;
    marker[4] = 0u;
    hal_time_imx_init();
    volatile uint32_t *cscmr1 = (volatile uint32_t *)0x400fc01cu;
    volatile uint32_t *pfd528 = (volatile uint32_t *)0x400d8100u;
    *cscmr1 = (*cscmr1 & ~(3u << 29)) | (1u << 29);
    *pfd528 |= 0x800000u;
    if (hal_clock_imx_prepare_semc() != 0u) { marker[4] = 0x10u; for (;;) { } }
    if (hal_sd_init() != 0 || !hal_sd_ready()) {
        marker[4] = 0x20u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        for (;;) { }
    }
    if (hal_sd_read_block(0u, block) != 0 ||
        block[510] != 0x55u || block[511] != 0xaau) {
        marker[4] = 0x30u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        marker[7] = ((uint32_t)block[510] << 8) | block[511];
        marker[8] = hal_sd_last_fail.sub;
        for (;;) { }
    }
    if (hal_sd_set_clock(1) != 0) { marker[4] = 0x40u; for (;;) { } }
    for (unsigned i = 0; i < sizeof block; i++) block[i] = (uint8_t)(i ^ 0x5au);
    if (hal_sd_write_block(100000u, block) != 0) {
        marker[4] = 0x50u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        for (;;) { }
    }
    for (unsigned i = 0; i < sizeof block; i++) block[i] = 0u;
    if (hal_sd_read_block(100000u, block) != 0) {
        marker[4] = 0x60u;
        for (;;) { }
    }
    for (unsigned i = 0; i < sizeof block; i++)
        if (block[i] != (uint8_t)(i ^ 0x5au)) {
            marker[4] = 0x70u;
            for (;;) { }
        }
    if (hal_sd_sync() != 0 || hal_sd_writes != 1u || hal_sd_reads != 2u) {
        marker[4] = 0x80u;
        for (;;) { }
    }
    for (unsigned i = 0; i < sizeof block; i++) block[i] = (uint8_t)(i ^ 0x93u);
    hal_sd_block_t write;
    if (hal_sd_write_block_start(&write, 100001u, block, 500u) != 0) {
        marker[4] = 0x90u;
        for (;;) { }
    }
    if (hal_sd_sync() != -1 || hal_sd_read_block(0u, block) != -1) {
        marker[4] = 0x94u;
        for (;;) { }
    }
    uint64_t deadline = hal_micros() + 1000000u;
    int result;
    uint32_t yields = 0u;
    do {
        result = hal_sd_write_block_step(&write, 100u);
        if (result == 1) yields++;
    } while (result == 1 && hal_micros() < deadline);
    if (result != 0 || write.active || hal_sd_writes != 2u || !yields) {
        marker[4] = 0x91u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        marker[8] = write.words;
        for (;;) { }
    }
    for (unsigned i = 0; i < sizeof block; i++) block[i] = 0u;
    if (hal_sd_read_block(100001u, block) != 0 || hal_sd_sync() != 0) {
        marker[4] = 0x92u;
        for (;;) { }
    }
    for (unsigned i = 0; i < sizeof block; i++)
        if (block[i] != (uint8_t)(i ^ 0x93u)) {
            marker[4] = 0x93u;
            for (;;) { }
        }
    for (unsigned i = 0; i < sizeof blocks; i++)
        blocks[i] = (uint8_t)(i ^ (i >> 8) ^ 0x6du);
    hal_sd_multi_t multi;
    if (hal_sd_write_multi_start(&multi, 100003u, 3u) != 0) {
        marker[4] = 0xa0u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        marker[7] = hal_sd_last_fail.sub;
        for (;;) { }
    }
    deadline = hal_micros() + 1000000u;
    yields = 0u;
    do {
        result = hal_sd_write_multi_step(&multi,
                 blocks + multi.index * 512u, 100u);
        if (result == 1) yields++;
    } while (result == 1 && hal_micros() < deadline);
    if (result != 0 || multi.active || multi.index != 3u ||
        hal_sd_writes != 5u || !yields || hal_sd_sync() != 0) {
        marker[4] = 0xa1u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        marker[8] = multi.index;
        for (;;) { }
    }
    for (unsigned sector = 0u; sector < 3u; sector++) {
        if (hal_sd_read_block(100003u + sector, block) != 0) {
            marker[4] = 0xa2u;
            for (;;) { }
        }
        for (unsigned i = 0u; i < sizeof block; i++)
            if (block[i] != blocks[sector * 512u + i]) {
                marker[4] = 0xa3u;
                for (;;) { }
            }
    }
    for (unsigned i = 0u; i < sizeof blocks; i++) blocks[i] = 0u;
    uint32_t reads_before = hal_sd_reads;
    if (hal_sd_read_blocks(100003u, blocks, 3u) != 0 ||
        hal_sd_reads != reads_before + 3u ||
        hal_sd_read_blocks(100003u, blocks, 0u) != 0) {
        marker[4] = 0xb0u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        marker[8] = hal_sd_last_fail.sub;
        for (;;) { }
    }
    for (unsigned i = 0u; i < sizeof blocks; i++)
        if (blocks[i] != (uint8_t)(i ^ (i >> 8) ^ 0x6du)) {
            marker[4] = 0xb1u;
            marker[8] = i;
            for (;;) { }
        }
    hal_sd_multi_use_acmd23 = 0u;
    hal_sd_multi_use_ac12 = 0u;
    if (hal_sd_write_multi_start(&multi, 100006u, 2u) != 0) {
        marker[4] = 0xa4u;
        for (;;) { }
    }
    deadline = hal_micros() + 1000000u;
    do {
        result = hal_sd_write_multi_step(&multi,
                 blocks + multi.index * 512u, 100u);
    } while (result == 1 && hal_micros() < deadline);
    if (result != 0 || multi.active || multi.index != 2u ||
        hal_sd_writes != 7u || hal_sd_sync() != 0) {
        marker[4] = 0xa5u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        marker[8] = multi.index;
        for (;;) { }
    }
    for (unsigned sector = 0u; sector < 2u; sector++) {
        if (hal_sd_read_block(100006u + sector, block) != 0) {
            marker[4] = 0xa6u;
            for (;;) { }
        }
        for (unsigned i = 0u; i < sizeof block; i++)
            if (block[i] != blocks[sector * 512u + i]) {
                marker[4] = 0xa7u;
                for (;;) { }
            }
    }
    hal_sd_multi_use_acmd23 = hal_sd_multi_use_ac12 = 1u;
    if (hal_sd_write_multi_start(&multi, 100008u, 2u) != 0) {
        marker[4] = 0xa8u;
        for (;;) { }
    }
    hal_sd_write_multi_abort(&multi);
    if (multi.active || hal_sd_ready() || hal_sd_init() != 0 ||
        hal_sd_read_block(0u, block) != 0 ||
        block[510] != 0x55u || block[511] != 0xaau) {
        marker[4] = 0xa9u;
        marker[5] = hal_sd_last_fail.code;
        for (;;) { }
    }
    if (hal_sd_write_block_start(&write, 100002u, block, 500u) != 0) {
        marker[4] = 0x95u;
        for (;;) { }
    }
    hal_sd_write_block_abort(&write);
    if (write.active || hal_sd_ready() || hal_sd_init() != 0 ||
        hal_sd_read_block(0u, block) != 0 ||
        block[510] != 0x55u || block[511] != 0xaau) {
        marker[4] = 0x96u;
        marker[5] = hal_sd_last_fail.code;
        marker[6] = hal_sd_last_fail.irqstat;
        for (;;) { }
    }
    marker[4] = 0x53442121u; /* SD!! */
    for (;;) { }
}
