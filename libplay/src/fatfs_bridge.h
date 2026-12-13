/* SPDX-License-Identifier: MIT */
#pragma once
#include "fat32.h"

/* exFAT support behind libplay's existing block-device file API. FatFs and
 * its diskio callbacks have no application-specific dependencies. */
int fatfs_bridge_mount(fat32_t *fs);
int fatfs_bridge_list(fat32_t *fs, const char *path,
                      fat32_list_cb cb, void *ctx);
int fatfs_bridge_read_file(fat32_t *fs, const char *path, void *buf,
                           uint32_t cap, uint32_t *len);
int fatfs_bridge_write_file(fat32_t *fs, const char *path,
                            const void *data, uint32_t len);
int fatfs_bridge_rename(fat32_t *fs, const char *oldpath,
                        const char *newname);
int fatfs_bridge_unlink(fat32_t *fs, const char *path);
int fatfs_bridge_exists(fat32_t *fs, const char *path);
int fatfs_bridge_open_read(fat32_t *fs, const char *path, fat32_file_t *f);
int fatfs_bridge_open_write(fat32_t *fs, const char *path, uint32_t reserve,
                            fat32_file_t *f);
int fatfs_bridge_file_read(fat32_file_t *f, void *buf, uint32_t n,
                           uint32_t *got);
int fatfs_bridge_file_write(fat32_file_t *f, const void *buf, uint32_t n,
                            uint32_t *put);
int fatfs_bridge_file_sync(fat32_file_t *f);
int fatfs_bridge_file_close(fat32_file_t *f);
int fatfs_bridge_file_set_pos(fat32_file_t *f, uint32_t pos);
int fatfs_bridge_sync(fat32_t *fs);
