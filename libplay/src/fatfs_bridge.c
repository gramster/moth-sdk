/* SPDX-License-Identifier: MIT */
/* Portable exFAT bridge for libplay block-device callbacks. The FatFs core is
 * vendored separately under libplay/vendor/fatfs with its upstream license. */
#include "fatfs_bridge.h"
#include "../vendor/fatfs/ff.h"
#include "../vendor/fatfs/diskio.h"
#include <string.h>

#define FILE_SLOTS 8u
static FATFS volume;
static FIL files[FILE_SLOTS];
static uint8_t used[FILE_SLOTS];
static const fat32_dev_t *device;

/* FatFs diskio uses one physical drive. Card setup remains the board HAL's
 * responsibility; this layer only translates block reads and writes. */
DSTATUS disk_initialize(BYTE pdrv)
{
    return pdrv == 0u && device && device->read ? 0u : STA_NOINIT;
}

DSTATUS disk_status(BYTE pdrv)
{
    return disk_initialize(pdrv);
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    if (disk_status(pdrv) != 0u || !buff || !count ||
        sector > UINT32_MAX || count > UINT32_MAX - (uint32_t)sector)
        return RES_PARERR;
    if (count > 1u && device->read_multi &&
        device->read_multi(device->ctx, (uint32_t)sector, buff, count) == 0)
        return RES_OK;
    for (UINT i = 0u; i < count; ++i)
        if (device->read(device->ctx, (uint32_t)sector + i,
                         buff + (size_t)i * 512u) != 0)
            return RES_ERROR;
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    if (disk_status(pdrv) != 0u || !device->write || !buff || !count ||
        sector > UINT32_MAX || count > UINT32_MAX - (uint32_t)sector)
        return RES_PARERR;
    for (UINT i = 0u; i < count; ++i)
        if (device->write(device->ctx, (uint32_t)sector + i,
                          buff + (size_t)i * 512u) != 0)
            return RES_ERROR;
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (disk_status(pdrv) != 0u) return RES_NOTRDY;
    switch (cmd) {
    case CTRL_SYNC:
        return !device->sync || device->sync(device->ctx) == 0 ?
               RES_OK : RES_ERROR;
    case GET_SECTOR_SIZE:
        if (!buff) return RES_PARERR;
        *(WORD *)buff = 512u;
        return RES_OK;
    case GET_BLOCK_SIZE:
        if (!buff) return RES_PARERR;
        *(DWORD *)buff = 1u;
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

static FIL *slot_alloc(uint8_t *slot)
{
    for (unsigned i = 0u; i < FILE_SLOTS; ++i) {
        if (used[i]) continue;
        used[i] = 1u;
        *slot = (uint8_t)(i + 1u);
        memset(&files[i], 0, sizeof files[i]);
        return &files[i];
    }
    return 0;
}

static FIL *slot_file(const fat32_file_t *f)
{
    unsigned i;
    if (!f || f->exfat_slot == 0u) return 0;
    i = f->exfat_slot - 1u;
    return i < FILE_SLOTS && used[i] ? &files[i] : 0;
}

static void slot_release(uint8_t slot)
{
    if (slot && slot <= FILE_SLOTS) used[slot - 1u] = 0u;
}

int fatfs_bridge_mount(fat32_t *fs)
{
    if (!fs || !fs->dev.read) return -1;
    (void)f_mount(0, "0:", 0);
    memset(&volume, 0, sizeof volume);
    memset(used, 0, sizeof used);
    device = &fs->dev;
    if (f_mount(&volume, "0:", 1) != FR_OK) return -1;
    if (volume.fs_type != FS_EXFAT) return -1;
    fs->exfat = 1u;
    fs->cluster_size = (uint32_t)volume.csize * 512u;
    fs->max_cluster = volume.n_fatent > 1u ? volume.n_fatent - 1u : 0u;
    return 0;
}

int fatfs_bridge_list(fat32_t *fs, const char *path,
                      fat32_list_cb cb, void *ctx)
{
    DIR dir;
    FILINFO info;
    FRESULT rc;
    if (!fs || !fs->exfat || !path) return -1;
    if (f_opendir(&dir, path) != FR_OK) return -1;
    for (;;) {
        rc = f_readdir(&dir, &info);
        if (rc != FR_OK) break;
        if (info.fname[0] == '\0') break;
        if (cb) {
            fat32_entry_t ent;
            size_t n = strlen(info.fname);
            memset(&ent, 0, sizeof ent);
            if (n >= sizeof ent.name) n = sizeof ent.name - 1u;
            memcpy(ent.name, info.fname, n);
            ent.attr = info.fattrib;
            ent.size = info.fsize > UINT32_MAX ? UINT32_MAX :
                       (uint32_t)info.fsize;
            cb(ctx, &ent);
        }
    }
    (void)f_closedir(&dir);
    return rc == FR_OK ? 0 : -1;
}

int fatfs_bridge_open_read(fat32_t *fs, const char *path, fat32_file_t *f)
{
    uint8_t slot = 0u;
    FIL *fp;
    if (!fs || !fs->exfat || !path || !f) return -1;
    memset(f, 0, sizeof *f);
    fp = slot_alloc(&slot);
    if (!fp) return -1;
    if (f_open(fp, path, FA_READ) != FR_OK) {
        slot_release(slot);
        return -1;
    }
    if (f_size(fp) > UINT32_MAX) {
        (void)f_close(fp);
        slot_release(slot);
        return -1;
    }
    f->fs = fs;
    f->size = (uint32_t)f_size(fp);
    f->exfat_slot = slot;
    return 0;
}

int fatfs_bridge_open_write(fat32_t *fs, const char *path, uint32_t reserve,
                            fat32_file_t *f)
{
    uint8_t slot = 0u;
    FIL *fp;
    if (!fs || !fs->exfat || !path || !f) return -1;
    memset(f, 0, sizeof *f);
    fp = slot_alloc(&slot);
    if (!fp) return -1;
    if (f_open(fp, path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
        slot_release(slot);
        return -1;
    }
    /* A known-size project save reserves space before the incremental write.
     * If a contiguous run is unavailable, normal FatFs allocation remains
     * valid, so the save can still proceed. */
    if (reserve && f_expand(fp, reserve, 1u) != FR_OK)
        (void)f_lseek(fp, 0u);
    f->fs = fs;
    f->mode = 1u;
    f->size = reserve;
    f->exfat_slot = slot;
    return 0;
}

int fatfs_bridge_file_read(fat32_file_t *f, void *buf, uint32_t n,
                           uint32_t *got)
{
    UINT nr = 0u;
    FIL *fp = slot_file(f);
    if (got) *got = 0u;
    if (!fp || !buf || f->mode != 0u || f_read(fp, buf, n, &nr) != FR_OK)
        return -1;
    f->pos = (uint32_t)f_tell(fp);
    if (got) *got = nr;
    return 0;
}

int fatfs_bridge_file_write(fat32_file_t *f, const void *buf, uint32_t n,
                            uint32_t *put)
{
    UINT nw = 0u;
    FIL *fp = slot_file(f);
    if (put) *put = 0u;
    if (!fp || !buf || f->mode != 1u || f_write(fp, buf, n, &nw) != FR_OK)
        return -1;
    f->pos = (uint32_t)f_tell(fp);
    if (f->size < f->pos) f->size = f->pos;
    if (put) *put = nw;
    return nw == n ? 0 : -1;
}

int fatfs_bridge_file_sync(fat32_file_t *f)
{
    FIL *fp = slot_file(f);
    return fp && f_sync(fp) == FR_OK ? 0 : -1;
}

int fatfs_bridge_file_close(fat32_file_t *f)
{
    FIL *fp = slot_file(f);
    FRESULT rc;
    if (!fp) return -1;
    rc = f_close(fp);
    slot_release(f->exfat_slot);
    f->exfat_slot = 0u;
    return rc == FR_OK ? 0 : -1;
}

int fatfs_bridge_file_set_pos(fat32_file_t *f, uint32_t pos)
{
    FIL *fp = slot_file(f);
    if (!fp || f_lseek(fp, pos) != FR_OK) return -1;
    f->pos = (uint32_t)f_tell(fp);
    return f->pos == pos ? 0 : -1;
}

int fatfs_bridge_read_file(fat32_t *fs, const char *path, void *buf,
                           uint32_t cap, uint32_t *len)
{
    fat32_file_t f;
    uint32_t n = 0u;
    if (len) *len = 0u;
    if (fatfs_bridge_open_read(fs, path, &f) != 0) return -1;
    if (f.size > cap) { (void)fatfs_bridge_file_close(&f); return -1; }
    if (fatfs_bridge_file_read(&f, buf, f.size, &n) != 0 || n != f.size) {
        (void)fatfs_bridge_file_close(&f);
        return -1;
    }
    if (fatfs_bridge_file_close(&f) != 0) return -1;
    if (len) *len = n;
    return 0;
}

int fatfs_bridge_write_file(fat32_t *fs, const char *path,
                            const void *data, uint32_t len)
{
    fat32_file_t f;
    uint32_t n = 0u;
    if (fatfs_bridge_open_write(fs, path, len, &f) != 0) return -1;
    if (len && (fatfs_bridge_file_write(&f, data, len, &n) != 0 || n != len)) {
        (void)fatfs_bridge_file_close(&f);
        return -1;
    }
    return fatfs_bridge_file_close(&f);
}

int fatfs_bridge_rename(fat32_t *fs, const char *oldpath,
                        const char *newname)
{
    char dst[256];
    const char *slash;
    size_t prefix, n;
    if (!fs || !fs->exfat || !oldpath || !newname ||
        strchr(newname, '/') != 0) return -1;
    slash = strrchr(oldpath, '/');
    prefix = slash ? (size_t)(slash - oldpath + 1) : 0u;
    n = strlen(newname);
    if (prefix + n >= sizeof dst) return -1;
    memcpy(dst, oldpath, prefix);
    memcpy(dst + prefix, newname, n + 1u);
    return f_rename(oldpath, dst) == FR_OK ? 0 : -1;
}

int fatfs_bridge_unlink(fat32_t *fs, const char *path)
{
    return fs && fs->exfat && path && f_unlink(path) == FR_OK ? 0 : -1;
}

int fatfs_bridge_exists(fat32_t *fs, const char *path)
{
    FILINFO info;
    return fs && fs->exfat && path && f_stat(path, &info) == FR_OK;
}

int fatfs_bridge_sync(fat32_t *fs)
{
    return fs && fs->exfat && (!device->sync || device->sync(device->ctx) == 0)
        ? 0 : -1;
}
