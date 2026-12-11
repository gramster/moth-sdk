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


if __name__ == "__main__":
    unittest.main(verbosity=2)
