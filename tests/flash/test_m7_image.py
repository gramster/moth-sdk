#!/usr/bin/env python3
"""Offline RT package checks without distributing a stock firmware stream."""
import os
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import make_m7_image as image  # noqa: E402
from ppf import mem_to_hex  # noqa: E402


def stream(base, payload, start=None):
    return mem_to_hex({base + offset: byte for offset, byte in
                       enumerate(payload)}, start=start)


def stock_fixture():
    k66 = bytearray(b"\xff" * 0x500)
    k66[:8] = (0x20030000).to_bytes(4, "little") + \
              (0x1d1).to_bytes(4, "little")
    k66[0x40c:0x40e] = b"\xde\xf9"
    rt = (0x20060000).to_bytes(4, "little") + \
         (0x60020009).to_bytes(4, "little") + b"\xff" * 8
    return stream(0, k66) + stream(0x60020000, rt, 0x60020009)


class M7ImageTests(unittest.TestCase):
    def test_companion_preserved_exactly(self):
        stock = stock_fixture()
        first = stock[:stock.index(b":00000001FF\r\n") + 13]
        self.assertEqual(image.k66_companion(stock), first)
        rt_app = (0x20040000).to_bytes(4, "little") + \
                 (0x60020009).to_bytes(4, "little") + b"\xff" * 8
        with patch.object(image, "vector_from_elf",
                          return_value=(0x60020000, rt_app[:8])):
            result = image.package("rt", rt_app, b"", stock)
            self.assertTrue(result.startswith(first))
            self.assertEqual(result.count(b":00000001FF\r\n"), 2)
            with self.assertRaisesRegex(ValueError, "only for original Play RT"):
                image.package("plus", rt_app, b"", stock)

    def test_rt_stock_record_layout_and_padding(self):
        stock = stock_fixture()
        first = image.k66_companion(stock)
        old_rt = (0x20060000).to_bytes(4, "little") + \
                 (0x60020009).to_bytes(4, "little") + bytes(range(24))
        stock = first + stream(0x60020000, old_rt, 0x60020009)
        new_rt = (0x20040000).to_bytes(4, "little") + \
                 (0x6002000d).to_bytes(4, "little") + b"NEWBYTES"
        with patch.object(image, "vector_from_elf",
                          return_value=(0x60020000, new_rt[:8])):
            result = image.package("rt", new_rt, b"", stock)
        self.assertTrue(result.startswith(first))
        old_lines = stock[len(first):].splitlines()
        new_lines = result[len(first):].splitlines()
        self.assertEqual(len(old_lines), len(new_lines))
        for old, new in zip(old_lines, new_lines):
            self.assertEqual(old[1:9], new[1:9])  # length, offset and type
            self.assertEqual(sum(bytes.fromhex(new[1:].decode())) & 0xff, 0)
            if old[7:9] in (b"01", b"04"):
                self.assertEqual(old, new)
        data = b"".join(bytes.fromhex(line[9:-2].decode()) for line in new_lines
                        if line[7:9] == b"00")
        self.assertEqual(data, new_rt + b"\xff" * (len(old_rt) - len(new_rt)))
        self.assertIn(b":040000056002000D", result)
        with patch.object(image, "vector_from_elf",
                          return_value=(0x60020000, new_rt[:8])):
            with self.assertRaisesRegex(ValueError, "exceeds stock application"):
                image.package("rt", new_rt + b"X" * len(old_rt), b"", stock)

    def test_rt_stock_boot_layout(self):
        first = image.k66_companion(stock_fixture())
        stock_rt = bytearray(b"\xff" * 0x500)
        stock_rt[:8] = (0x20060000).to_bytes(4, "little") + \
                       (0x6002032d).to_bytes(4, "little")
        stock_rt[0x32c:0x330] = bytes.fromhex("72 b6 1f 4b")
        stock = first + stream(0x60020000, stock_rt, 0x6002032d)
        app = (0x20040000).to_bytes(4, "little") + \
              (0x6002072d).to_bytes(4, "little") + b"RT APP"
        with patch.object(image, "vector_from_elf",
                          return_value=(0x60020400, app[:8])):
            result = image.package("rt", app, b"", stock,
                                   rt_stock_boot=True)
        self.assertTrue(result.startswith(first))
        rows = result[len(first):].splitlines()
        self.assertEqual(len(rows), len(stock[len(first):].splitlines()))
        data = b"".join(bytes.fromhex(row[9:-2].decode()) for row in rows
                        if row[7:9] == b"00")
        self.assertEqual(data[:8], stock_rt[:8])
        self.assertEqual(data[0x32c:0x330], bytes.fromhex("00 f0 fe b9"))
        self.assertEqual(data[0x400:0x400 + len(app)], app)
        self.assertEqual(data[0x400 + len(app):],
                         b"\xff" * (len(stock_rt) - 0x400 - len(app)))
        self.assertIn(b":040000056002032D", result)
        bad_stock_rt = bytearray(stock_rt)
        bad_stock_rt[0x32c] = 0
        bad_stock = first + stream(0x60020000, bad_stock_rt, 0x6002032d)
        with patch.object(image, "vector_from_elf",
                          return_value=(0x60020400, app[:8])):
            with self.assertRaisesRegex(ValueError, "stock RT v1.6.0"):
                image.package("rt", app, b"", bad_stock,
                              rt_stock_boot=True)

    def test_plus_stock_layout_and_validation(self):
        origin = 0x60030000
        stock_app = (0x20060000).to_bytes(4, "little") + \
                    (origin + 9).to_bytes(4, "little") + bytes(range(24))
        stock = stream(origin, stock_app, origin + 9)
        self.assertEqual(image.checked_plus_stock(stock), stock)
        app = (0x20040000).to_bytes(4, "little") + \
              (origin + 13).to_bytes(4, "little") + b"NEWBYTES"
        with patch.object(image, "vector_from_elf",
                          return_value=(origin, app[:8])):
            result = image.package("plus", app, b"", stock_plus=stock)
            with self.assertRaisesRegex(ValueError, "only for Play\\+"):
                image.package("rt", app, b"", stock_plus=stock)
        old_lines, new_lines = stock.splitlines(), result.splitlines()
        self.assertEqual(len(old_lines), len(new_lines))
        self.assertTrue(all(a[1:9] == b[1:9] for a, b in zip(old_lines, new_lines)))
        self.assertTrue(all(sum(bytes.fromhex(b[1:].decode())) & 0xff == 0
                            for b in new_lines))
        data = b"".join(bytes.fromhex(line[9:-2].decode()) for line in new_lines
                        if line[7:9] == b"00")
        self.assertEqual(data, app + b"\xff" * (len(stock_app) - len(app)))
        self.assertIn(b":040000056003000D", result)
        with self.assertRaisesRegex(ValueError, "checksum"):
            image.checked_plus_stock(stock.replace(b":10000000", b":10000001", 1))
        with self.assertRaisesRegex(ValueError, "records after EOF"):
            image.checked_plus_stock(stock + stock)

    def test_rejects_damaged_or_wrong_stock(self):
        stock = stock_fixture()
        with self.assertRaisesRegex(ValueError, "two complete streams"):
            image.k66_companion(stock[:stock.index(b":00000001FF\r\n") + 13])
        with self.assertRaisesRegex(ValueError, "checksum"):
            image.k66_companion(stock.replace(b":10000000", b":10000001", 1))
        unsafe_k66 = bytearray(b"\xff" * 0x500)
        unsafe_k66[:8] = (0x20030000).to_bytes(4, "little") + \
                         (0x1d1).to_bytes(4, "little")
        bad = stream(0, unsafe_k66) + \
              stream(0x60020000,
                     (0x20060000).to_bytes(4, "little") +
                     (0x60020009).to_bytes(4, "little"), 0x60020009)
        with self.assertRaisesRegex(ValueError, "unsafe K66 flash configuration"):
            image.k66_companion(bad)
        bad_rt = stream(0, bytes(unsafe_k66[:0x40c]) +
                        b"\xde\xf9" + bytes(unsafe_k66[0x40e:])) + \
                 stream(0x60020000,
                        (0x20060004).to_bytes(4, "little") +
                        (0x60020009).to_bytes(4, "little"), 0x60020009)
        with self.assertRaisesRegex(ValueError, "invalid RT vectors"):
            image.k66_companion(bad_rt)
        wrong_rt = stock_fixture().replace(b":02000004600298", b":02000004600397")
        with self.assertRaises(ValueError):
            image.k66_companion(wrong_rt)
        extra = stock + stream(0x60030000, b"12345678")
        with self.assertRaisesRegex(ValueError, "two complete streams"):
            image.k66_companion(extra)

    def test_local_stock_when_supplied(self):
        path = os.environ.get("PLAY_RT_STOCK_PPF")
        if not path:
            self.skipTest("set PLAY_RT_STOCK_PPF for a local stock image")
        stock = Path(path).read_bytes()
        first = image.k66_companion(stock)
        self.assertTrue(stock.startswith(first))
        self.assertLess(len(first), len(stock))

    def test_local_plus_stock_when_supplied(self):
        path = os.environ.get("PLAY_PLUS_STOCK_PPF")
        if not path:
            self.skipTest("set PLAY_PLUS_STOCK_PPF for a local stock image")
        stock = Path(path).read_bytes()
        self.assertEqual(image.checked_plus_stock(stock), stock)


if __name__ == "__main__":
    unittest.main(verbosity=2)
