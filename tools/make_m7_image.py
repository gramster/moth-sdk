#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Package an RT1062 application binary as an offline Play-family HEX image.

This checks the board origin, reset vector, FlexRAM stack bound, and flash
window. Bootloader acceptance and on-device recovery remain unverified.
"""
import argparse
import struct
from pathlib import Path

from ppf import mem_to_hex


BOARDS = {
    "rt": (0x60020000, 0x1E0000),
    "plus": (0x60030000, 0x1D0000),
}
DTCM_START = 0x20000000
DTCM_END = 0x20040000


def vector_from_elf(elf: bytes) -> tuple[int, bytes]:
    if len(elf) < 52 or elf[:6] != b"\x7fELF\x01\x01" or \
            struct.unpack_from("<H", elf, 18)[0] != 40:
        raise ValueError("expected a little-endian ARM ELF32 image")
    shoff = struct.unpack_from("<I", elf, 32)[0]
    shentsize, shnum, strindex = struct.unpack_from("<HHH", elf, 46)
    if shentsize < 40 or shnum == 0 or strindex >= shnum or \
            shoff + shentsize * shnum > len(elf):
        raise ValueError("invalid ELF section table")
    headers = [struct.unpack_from("<IIIIIIIIII", elf, shoff + i * shentsize)
               for i in range(shnum)]
    strings = headers[strindex]
    if strings[4] + strings[5] > len(elf):
        raise ValueError("invalid ELF section names")
    names = elf[strings[4]:strings[4] + strings[5]]
    for section in headers:
        name = section[0]
        if name >= len(names):
            continue
        end = names.find(b"\0", name)
        if names[name:end] == b".isr_vector":
            address, offset, size = section[3:6]
            if size < 8 or offset + size > len(elf):
                raise ValueError("invalid ELF vector section")
            return address, elf[offset:offset + size]
    raise ValueError("ELF has no vector section")


def package(board: str, binary: bytes, elf: bytes) -> bytes:
    origin, window = BOARDS[board]
    vector_address, vector = vector_from_elf(elf)
    if vector_address != origin or not binary.startswith(vector):
        raise ValueError(f"{board}: ELF vector origin or binary content mismatch")
    if len(binary) < 8 or len(binary) > window:
        raise ValueError(f"{board}: binary size {len(binary):#x} outside 8..{window:#x}")
    stack, reset = struct.unpack_from("<II", binary)
    if not DTCM_START < stack <= DTCM_END or stack & 7:
        raise ValueError(f"{board}: stack {stack:#x} outside configured DTCM")
    if not reset & 1 or not origin <= (reset & ~1) < origin + len(binary):
        raise ValueError(f"{board}: reset {reset:#x} outside application image")
    memory = {origin + offset: value for offset, value in enumerate(binary)}
    return mem_to_hex(memory, start=reset)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--board", choices=BOARDS, required=True)
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--elf", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    binary = args.input.read_bytes()
    image = package(args.board, binary, args.elf.read_bytes())
    args.output.write_bytes(image)
    print(f"{args.board}: {len(binary)} binary bytes -> {args.output} "
          f"({len(image)} HEX bytes); offline structure only")


if __name__ == "__main__":
    main()
