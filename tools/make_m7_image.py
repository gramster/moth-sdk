#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Package an RT1062 application binary as an offline Play-family HEX image.

This checks the board origin, reset vector, FlexRAM stack bound, and flash
window. A user-supplied stock PPF can provide the original Play's unchanged
K66 companion and the known RT or Play+ HEX record layout.
"""
import argparse
import re
import struct
from pathlib import Path
from typing import Optional

from ppf import mem_to_hex


def board_contracts():
    """Read the same literal M7 image limits consumed by application builds."""
    profile = (Path(__file__).resolve().parents[1] /
               "libplay/boards/imx/app_sources.mk").read_text()
    values = {}
    for match in re.finditer(
            r"^LP_IMX_(RT|PLUS)_(APP_ORIGIN|FLASH_LENGTH)\s*:=\s*"
            r"(0x[0-9a-fA-F]+)\s*$", profile, re.MULTILINE):
        key = (match.group(1).lower(), match.group(2))
        if key in values:
            raise ValueError(f"duplicate SDK board contract {key}")
        values[key] = int(match.group(3), 16)
    expected = {(board, field) for board in ("rt", "plus")
                for field in ("APP_ORIGIN", "FLASH_LENGTH")}
    if set(values) != expected:
        raise ValueError("incomplete SDK M7 board contract")
    boards = {board: (values[board, "APP_ORIGIN"],
                      values[board, "FLASH_LENGTH"])
              for board in ("rt", "plus")}
    if any(origin + length != 0x60200000 for origin, length in boards.values()):
        raise ValueError("SDK M7 package window exceeds conservative flash bound")
    return boards


BOARDS = board_contracts()
DTCM_START = 0x20000000
DTCM_END = 0x20040000
RT_BOOT_BLOCK_BYTES = 0x400
RT_STOCK_RESET = 0x6002032d
RT_RELOCATED_RESET = 0x6002072d
RT_BOOT_BRANCH = bytes.fromhex("00 f0 fe b9")


def k66_companion(stock: bytes) -> bytes:
    """Return a checked first stream from a two-stream original Play PPF.

    Preserve the user's K66 records exactly, including their record sizes and
    address encoding. Never synthesize a K66 image from the RT application.
    """
    streams = []
    stream = bytearray()
    base = 0
    data = {}
    stream_data = []
    starts = []
    for number, line in enumerate(stock.splitlines(keepends=True), 1):
        if not line.endswith(b"\r\n") or not line.startswith(b":"):
            raise ValueError(f"stock PPF record {number}: expected CRLF Intel HEX")
        try:
            row = bytes.fromhex(line[1:-2].decode("ascii"))
        except (ValueError, UnicodeDecodeError) as exc:
            raise ValueError(f"stock PPF record {number}: invalid HEX") from exc
        if len(row) < 5 or len(row) != row[0] + 5 or sum(row) & 0xff:
            raise ValueError(f"stock PPF record {number}: length/checksum failure")
        count = row[0]
        offset = int.from_bytes(row[1:3], "big")
        kind = row[3]
        payload = row[4:-1]
        if kind == 0:
            if not count or base + offset + count > 0x100000000:
                raise ValueError(f"stock PPF record {number}: invalid data range")
            for index, value in enumerate(payload):
                address = base + offset + index
                if address in data:
                    raise ValueError(f"stock PPF record {number}: overlapping data")
                data[address] = value
        elif kind in (2, 4):
            if count != 2 or offset:
                raise ValueError(f"stock PPF record {number}: invalid address record")
            base = int.from_bytes(payload, "big") << (4 if kind == 2 else 16)
        elif kind == 5:
            if count != 4 or offset:
                raise ValueError(f"stock PPF record {number}: invalid start record")
            starts.append(int.from_bytes(payload, "big"))
        elif kind == 1:
            if count or offset or not data:
                raise ValueError(f"stock PPF record {number}: invalid EOF")
            stream.extend(line)
            streams.append(bytes(stream))
            stream_data.append((data, starts))
            stream, base, data, starts = bytearray(), 0, {}, []
            continue
        else:
            raise ValueError(f"stock PPF record {number}: unsupported record type")
        stream.extend(line)
    if stream or len(streams) != 2:
        raise ValueError("stock Play PPF must contain exactly two complete streams")
    k66, k66_starts = stream_data[0]
    rt, rt_starts = stream_data[1]
    if k66_starts or min(k66) != 0 or max(k66) >= 0xB1000 or \
            len(k66) != max(k66) + 1 or len(k66) < 0x500:
        raise ValueError("stock Play PPF has an invalid K66 companion range")
    stack = int.from_bytes(bytes(k66[i] for i in range(4)), "little")
    reset = int.from_bytes(bytes(k66[i] for i in range(4, 8)), "little")
    if not 0x20000000 < stack <= 0x20040000 or stack & 7 or \
            not reset & 1 or not 0x1d0 <= (reset & ~1) < len(k66):
        raise ValueError("stock Play PPF has invalid K66 vectors")
    if bytes(k66[i] for i in range(0x400, 0x410)) != \
            b"\xff" * 12 + b"\xde\xf9\xff\xff":
        raise ValueError("stock Play PPF has unsafe K66 flash configuration")
    if min(rt) != BOARDS["rt"][0] or max(rt) >= 0x60200000 or \
            len(rt) != max(rt) - min(rt) + 1 or len(rt_starts) != 1:
        raise ValueError("stock Play PPF has an invalid RT stream")
    rt_stack = int.from_bytes(bytes(rt[BOARDS["rt"][0] + i] for i in range(4)),
                              "little")
    rt_reset = int.from_bytes(bytes(rt[BOARDS["rt"][0] + i] for i in range(4, 8)),
                              "little")
    if not 0x20000000 < rt_stack <= 0x20080000 or rt_stack & 7 or \
            rt_starts[0] != rt_reset or not rt_reset & 1 or \
            not BOARDS["rt"][0] <= (rt_reset & ~1) <= max(rt):
        raise ValueError("stock Play PPF has invalid RT vectors")
    return streams[0]


def image_in_stock_layout(stock_image: bytes, binary: bytes, origin: int,
                          reset: int) -> bytes:
    """Replace image bytes while keeping the stock stream's HEX record layout.

    The original Play updater's acceptance of other record layouts is
    unmeasured. Preserve every stock address/length/EOF record and fill the
    unused part of its existing RT window with erased flash bytes.
    """
    result = bytearray()
    base = 0
    last = origin - 1
    starts = 0
    for line in stock_image.splitlines(keepends=True):
        row = bytearray(bytes.fromhex(line[1:-2].decode("ascii")))
        count = row[0]
        offset = int.from_bytes(row[1:3], "big")
        kind = row[3]
        changed = False
        if kind == 0:
            address = base + offset
            last = max(last, address + count - 1)
            replacement = bytes(binary[address - origin:address - origin + count])
            replacement += b"\xff" * (count - len(replacement))
            if row[4:4 + count] != replacement:
                row[4:4 + count] = replacement
                changed = True
        elif kind == 2:
            base = int.from_bytes(row[4:6], "big") << 4
        elif kind == 4:
            base = int.from_bytes(row[4:6], "big") << 16
        elif kind == 5:
            starts += 1
            replacement = reset.to_bytes(4, "big")
            if row[4:8] != replacement:
                row[4:8] = replacement
                changed = True
        if changed:
            row[-1] = (-sum(row[:-1])) & 0xff
            line = b":" + row.hex().upper().encode("ascii") + b"\r\n"
        result.extend(line)
    if starts != 1 or origin + len(binary) - 1 > last:
        raise ValueError("binary exceeds stock application record window")
    return bytes(result)


def checked_plus_stock(stock: bytes) -> bytes:
    """Validate a user-supplied single-stream Play+ PPF before using its layout."""
    origin = BOARDS["plus"][0]
    base = 0
    data = {}
    starts = []
    eof = 0
    for number, line in enumerate(stock.splitlines(keepends=True), 1):
        if not line.endswith(b"\r\n") or not line.startswith(b":"):
            raise ValueError(f"stock Play+ record {number}: expected CRLF Intel HEX")
        try:
            row = bytes.fromhex(line[1:-2].decode("ascii"))
        except (ValueError, UnicodeDecodeError) as exc:
            raise ValueError(f"stock Play+ record {number}: invalid HEX") from exc
        if len(row) < 5 or len(row) != row[0] + 5 or sum(row) & 0xff:
            raise ValueError(f"stock Play+ record {number}: length/checksum failure")
        count = row[0]
        offset = int.from_bytes(row[1:3], "big")
        kind = row[3]
        payload = row[4:-1]
        if eof:
            raise ValueError("stock Play+ PPF has records after EOF")
        if kind == 0:
            address = base + offset
            if not count or address < origin or address + count > 0x60200000:
                raise ValueError("stock Play+ PPF has invalid data range")
            for index, value in enumerate(payload):
                if address + index in data:
                    raise ValueError("stock Play+ PPF has overlapping data")
                data[address + index] = value
        elif kind in (2, 4):
            if count != 2 or offset:
                raise ValueError("stock Play+ PPF has invalid address record")
            base = int.from_bytes(payload, "big") << (4 if kind == 2 else 16)
        elif kind == 5:
            if count != 4 or offset:
                raise ValueError("stock Play+ PPF has invalid start record")
            starts.append(int.from_bytes(payload, "big"))
        elif kind == 1:
            if count or offset:
                raise ValueError("stock Play+ PPF has invalid EOF")
            eof = 1
        else:
            raise ValueError("stock Play+ PPF has unsupported record type")
    if eof != 1 or len(starts) != 1 or not data or min(data) != origin or \
            len(data) != max(data) - origin + 1:
        raise ValueError("stock Play+ PPF must contain one contiguous stream")
    stack = int.from_bytes(bytes(data[origin + i] for i in range(4)), "little")
    reset = int.from_bytes(bytes(data[origin + i] for i in range(4, 8)), "little")
    if not 0x20000000 < stack <= 0x20080000 or stack & 7 or \
            starts[0] != reset or not reset & 1 or \
            not origin <= (reset & ~1) <= max(data):
        raise ValueError("stock Play+ PPF has invalid vectors")
    return stock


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


def stock_rt_boot_block(stock_rt: bytes) -> bytes:
    """Read the first RT application block from an already validated PPF."""
    block = bytearray(RT_BOOT_BLOCK_BYTES)
    present = bytearray(RT_BOOT_BLOCK_BYTES)
    base = 0
    origin = BOARDS["rt"][0]
    for line in stock_rt.splitlines():
        row = bytes.fromhex(line[1:].decode("ascii"))
        offset = int.from_bytes(row[1:3], "big")
        if row[3] == 4:
            base = int.from_bytes(row[4:6], "big") << 16
        elif row[3] == 2:
            base = int.from_bytes(row[4:6], "big") << 4
        elif row[3] == 0:
            address = base + offset - origin
            for index, value in enumerate(row[4:-1]):
                dest = address + index
                if 0 <= dest < len(block):
                    block[dest] = value
                    present[dest] = 1
    if not all(present):
        raise ValueError("stock RT first boot block is incomplete")
    if struct.unpack_from("<II", block) != (0x20060000, RT_STOCK_RESET) or \
            block[0x32c:0x330] != bytes.fromhex("72 b6 1f 4b"):
        raise ValueError("stock RT v1.6.0 boot block is required")
    return bytes(block)


def package_rt_stock_boot(binary: bytes, elf: bytes, stock_play: bytes) -> bytes:
    """Package the physical-booted RT layout with its stock first block.

    The app is linked 1 KiB above the normal origin. The stock reset vector
    and metadata remain intact; its first instruction branches to Moth's
    reset handler. Polyend's bytes come only from the caller's stock PPF.
    """
    origin, window = BOARDS["rt"]
    app_origin = origin + RT_BOOT_BLOCK_BYTES
    vector_address, vector = vector_from_elf(elf)
    if vector_address != app_origin or not binary.startswith(vector):
        raise ValueError("RT relocated ELF vector origin or binary mismatch")
    if len(binary) < 8 or len(binary) > window - RT_BOOT_BLOCK_BYTES:
        raise ValueError("RT relocated binary outside application window")
    stack, reset = struct.unpack_from("<II", binary)
    if not DTCM_START < stack <= DTCM_END or stack & 7 or \
            reset != RT_RELOCATED_RESET:
        raise ValueError("RT relocated stack or reset vector mismatch")
    companion = k66_companion(stock_play)
    block = bytearray(stock_rt_boot_block(stock_play[len(companion):]))
    block[0x32c:0x330] = RT_BOOT_BRANCH
    hybrid = bytes(block) + binary
    return companion + image_in_stock_layout(
        stock_play[len(companion):], hybrid, origin, RT_STOCK_RESET)


def package(board: str, binary: bytes, elf: bytes,
            stock_play: Optional[bytes] = None,
            stock_plus: Optional[bytes] = None,
            rt_stock_boot: bool = False) -> bytes:
    if rt_stock_boot:
        if board != "rt" or stock_play is None or stock_plus is not None:
            raise ValueError("RT stock boot requires original Play stock PPF")
        return package_rt_stock_boot(binary, elf, stock_play)
    if stock_play is not None and board != "rt":
        raise ValueError("K66 companion is valid only for original Play RT")
    if stock_plus is not None and board != "plus":
        raise ValueError("stock Play+ layout is valid only for Play+")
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
    if stock_play is not None:
        companion = k66_companion(stock_play)
        image = companion + image_in_stock_layout(
            stock_play[len(companion):], binary, origin, reset)
    elif stock_plus is not None:
        image = image_in_stock_layout(
            checked_plus_stock(stock_plus), binary, origin, reset)
    else:
        memory = {origin + offset: value for offset, value in enumerate(binary)}
        image = mem_to_hex(memory, start=reset)
    return image


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--board", choices=BOARDS, required=True)
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--elf", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--stock-play-ppf", type=Path,
                        help="user-supplied original Play PPF for unchanged K66 stream")
    parser.add_argument("--stock-plus-ppf", type=Path,
                        help="user-supplied Play+ PPF for stock HEX record layout")
    parser.add_argument("--rt-stock-boot", action="store_true",
                        help="use the physically booted Play RT v1.6.0 first-block layout")
    args = parser.parse_args()
    binary = args.input.read_bytes()
    image = package(args.board, binary, args.elf.read_bytes(),
                    args.stock_play_ppf.read_bytes() if args.stock_play_ppf else None,
                    args.stock_plus_ppf.read_bytes() if args.stock_plus_ppf else None,
                    args.rt_stock_boot)
    args.output.write_bytes(image)
    print(f"{args.board}: {len(binary)} binary bytes -> {args.output} "
          f"({len(image)} HEX bytes); "
          f"{'RT stock boot layout' if args.rt_stock_boot else 'offline structure only'}"
          f"{' with preserved K66 stream and RT layout' if args.stock_play_ppf else ''}"
          f"{' with stock Play+ layout' if args.stock_plus_ppf else ''}")


if __name__ == "__main__":
    main()
