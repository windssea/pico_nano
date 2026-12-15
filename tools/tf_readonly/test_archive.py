"""不连接设备的已用簇完整性回归。/ Offline used-cluster integrity tests."""
from pathlib import Path
import hashlib
import struct
import tempfile
import unittest

from archive import capture, verify


class SyntheticCard:
    """模拟单分区 FAT32，簇 9 未被目录引用。/ Single FAT32 partition with an unreferenced cluster 9."""
    capacity = 1+32+2*512+65525

    def __init__(self):
        self.meta = bytearray((1+32+2*512)*512)
        self.meta[510:512] = self.meta[1022:1024] = b"\x55\xaa"
        self.meta[450] = 12
        struct.pack_into("<II", self.meta, 454, 1, self.capacity-1)
        struct.pack_into("<HBHB", self.meta, 512+11, 512, 1, 32, 2)
        struct.pack_into("<II", self.meta, 512+32, self.capacity-1, 512)
        struct.pack_into("<I", self.meta, 512+44, 2)
        for sector in (33, 545):
            struct.pack_into("<4I", self.meta, sector*512, 0xffffff8, 0xfffffff, 3, 0xfffffff)
            struct.pack_into("<I", self.meta, sector*512+9*4, 0xfffffff)

    def read(self, start, n):
        if start*512 < len(self.meta):
            return self.meta[start*512:(start+n)*512]
        return bytes([start % 251]) * (512*n)

    def request(self, op, start=0, n=0):
        if op == 1:
            return b""
        if op != 3:
            raise AssertionError("Unexpected command")
        return hashlib.sha256(self.read(start, n)).digest()


class CaptureTests(unittest.TestCase):
    def test_full_and_corrupt(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)/"new"
            result = capture(SyntheticCard(), root)
            self.assertEqual(result["clusters"], 3)
            self.assertEqual(verify(root), result)
            with self.assertRaises(FileExistsError):
                capture(SyntheticCard(), root)
            (root/"verified"/"00000009-01.bin").write_bytes(bytes(512))
            with self.assertRaises(ValueError):
                verify(root)

    def test_mismatched_fat(self):
        with tempfile.TemporaryDirectory() as tmp:
            card = SyntheticCard()
            card.meta[545*512+8] ^= 1
            with self.assertRaises(ValueError):
                capture(card, Path(tmp)/"bad")


if __name__ == "__main__":
    unittest.main()
