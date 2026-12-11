#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Create a 64 MB MBR FAT32 image for the host FAT32 tests without mkfs.fat.

    python3 tests/fat32/mkimage.py <image>
"""
import struct
import sys
from pathlib import Path

SIZE = 64 * 1024 * 1024
PART_LBA = 2048
SECTOR = 512
RESERVED = 32
FATS = 2


def fat_sectors(total_sectors: int) -> int:
    """Solve the FAT/data-sector dependency for one-sector clusters."""
    sectors = 1
    while True:
        clusters = total_sectors - RESERVED - FATS * sectors
        needed = (clusters + 2) * 4
        needed = (needed + SECTOR - 1) // SECTOR
        if needed == sectors:
            if not 65525 <= clusters < 0x0FFFFFF5:
                raise ValueError("image size is outside FAT32 cluster limits")
            return sectors
        sectors = needed


def boot_sector(total_sectors: int, fatsz: int) -> bytes:
    b = bytearray(SECTOR)
    b[0:3] = b"\xeb\x58\x90"
    b[3:11] = b"MSDOS5.0"
    struct.pack_into("<H", b, 11, SECTOR)
    b[13] = 1                         # sectors per cluster
    struct.pack_into("<H", b, 14, RESERVED)
    b[16] = FATS
    b[21] = 0xF8                     # fixed disk
    struct.pack_into("<H", b, 24, 63)  # sectors per track
    struct.pack_into("<H", b, 26, 255) # heads
    struct.pack_into("<I", b, 28, PART_LBA)
    struct.pack_into("<I", b, 32, total_sectors)
    struct.pack_into("<I", b, 36, fatsz)
    struct.pack_into("<I", b, 44, 2)  # root cluster
    struct.pack_into("<H", b, 48, 1)  # FSInfo sector
    struct.pack_into("<H", b, 50, 6)  # backup boot sector
    b[64] = 0x80
    b[66] = 0x29
    struct.pack_into("<I", b, 67, 0x504C4159)
    b[71:82] = b"PLAYSDK    "
    b[82:90] = b"FAT32   "
    b[510:512] = b"\x55\xaa"
    return bytes(b)


def fsinfo_sector(free_clusters: int) -> bytes:
    b = bytearray(SECTOR)
    struct.pack_into("<I", b, 0, 0x41615252)
    struct.pack_into("<I", b, 484, 0x61417272)
    struct.pack_into("<I", b, 488, free_clusters)
    struct.pack_into("<I", b, 492, 3)  # next free cluster
    struct.pack_into("<I", b, 508, 0xAA550000)
    return bytes(b)


def main(path: str):
    p = Path(path)
    total = SIZE // SECTOR - PART_LBA
    fatsz = fat_sectors(total)
    clusters = total - RESERVED - FATS * fatsz
    with p.open("wb") as f:
        f.truncate(SIZE)
        mbr = bytearray(512)
        mbr[446 + 4] = 0x0C                 # FAT32 LBA
        struct.pack_into("<I", mbr, 446 + 8, PART_LBA)
        struct.pack_into("<I", mbr, 446 + 12, total)
        mbr[510:512] = b"\x55\xaa"
        f.seek(0)
        f.write(mbr)
        boot = boot_sector(total, fatsz)
        info = fsinfo_sector(clusters - 1)
        base = PART_LBA * SECTOR
        for offset, data in ((0, boot), (1, info), (6, boot), (7, info)):
            f.seek(base + offset * SECTOR)
            f.write(data)
        for fat in range(FATS):
            f.seek(base + (RESERVED + fat * fatsz) * SECTOR)
            f.write(struct.pack("<III", 0x0FFFFFF8, 0xFFFFFFFF, 0x0FFFFFFF))
    print(f"created {p} ({SIZE // (1024*1024)} MB, FAT32 at LBA {PART_LBA})")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print(f"usage: {sys.argv[0]} <image>", file=sys.stderr)
        sys.exit(2)
    main(sys.argv[1])
