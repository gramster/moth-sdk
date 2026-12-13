/* SPDX-License-Identifier: MIT */
/* Run against a disposable exFAT image, never a physical SD device. */
#include "fat32.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *image;
static fat32_t fs;
static uint8_t payload[8192];
static uint8_t result[8192];
static int saw_file;

static int block_read(void *ctx, uint32_t lba, void *buf)
{
    (void)ctx;
    return fseek(image, (long)lba * 512L, SEEK_SET) == 0 &&
           fread(buf, 1u, 512u, image) == 512u ? 0 : -1;
}

static int block_write(void *ctx, uint32_t lba, const void *buf)
{
    (void)ctx;
    return fseek(image, (long)lba * 512L, SEEK_SET) == 0 &&
           fwrite(buf, 1u, 512u, image) == 512u ? 0 : -1;
}

static int block_sync(void *ctx)
{
    (void)ctx;
    return fflush(image) == 0 ? 0 : -1;
}

static void list_cb(void *ctx, const fat32_entry_t *entry)
{
    (void)ctx;
    if (strcmp((const char *)entry->name, "MOTH.TST") == 0)
        saw_file = entry->size == sizeof payload;
}

int main(int argc, char **argv)
{
    fat32_dev_t dev = {block_read, block_write, 0, block_sync, 0, 0};
    fat32_file_t f;
    uint32_t n;
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: %s disposable-exfat-image [project-fixture]\n", argv[0]);
        return 2;
    }
    image = fopen(argv[1], "r+b");
    assert(image);
    for (unsigned i = 0u; i < sizeof payload; ++i)
        payload[i] = (uint8_t)(i * 37u + (i >> 5));
    assert(fat32_mount(&fs, &dev) == 0);
    assert(fs.exfat && fs.cluster_size >= 512u);
    assert(fat32_open_write_size(&fs, "/MOTH.TMP", sizeof payload, &f) == 0);
    for (unsigned i = 0u; i < sizeof payload; i += 512u) {
        n = 0u;
        assert(fat32_file_write(&f, payload + i, 512u, &n) == 0 && n == 512u);
    }
    assert(fat32_file_sync(&f) == 0);
    assert(fat32_file_close(&f) == 0);
    assert(fat32_rename(&fs, "/MOTH.TMP", "MOTH.TST") == 0);
    assert(fat32_sync(&fs) == 0);
    assert(fat32_mount(&fs, &dev) == 0);
    assert(fat32_list(&fs, "/", list_cb, 0) == 0 && saw_file);
    assert(fat32_open_read(&fs, "/MOTH.TST", &f) == 0);
    assert(f.size == sizeof payload);
    n = 0u;
    assert(fat32_file_read(&f, result, sizeof result, &n) == 0 &&
           n == sizeof result && memcmp(result, payload, sizeof result) == 0);
    assert(fat32_file_close(&f) == 0);
    assert(fat32_unlink(&fs, "/MOTH.TST") == 0);
    assert(fat32_sync(&fs) == 0);
    assert(fat32_mount(&fs, &dev) == 0);
    assert(!fat32_exists(&fs, "/MOTH.TST"));
    if (argc == 3) {
        FILE *fixture = fopen(argv[2], "rb");
        long size;
        uint8_t *data;
        assert(fixture && fseek(fixture, 0, SEEK_END) == 0);
        size = ftell(fixture);
        assert(size > 0 && size < 1024L * 1024L &&
               fseek(fixture, 0, SEEK_SET) == 0);
        data = malloc((size_t)size);
        assert(data && fread(data, 1u, (size_t)size, fixture) == (size_t)size);
        assert(fat32_write_file_atomic(&fs, "/COMPOSER.SYN", data,
                                       (uint32_t)size) == 0);
        free(data);
        fclose(fixture);
    }
    fclose(image);
    puts("exFAT mount, stream, rename, remount, list, read and unlink passed");
    return 0;
}
