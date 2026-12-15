"""只读探针协议，拒绝不匹配的回复。/ Read-only probe client with strict response checks."""
import hashlib
import os
import struct
import zlib


class Reader:
    def __init__(self, port):
        self.port = port
        self.seq = int.from_bytes(os.urandom(3), "little")
        self.capacity = 0

    def request(self, op, lba=0, count=0):
        if op not in (0, 1, 2, 3):
            raise ValueError("Invalid operation")
        if op < 2:
            if lba or count:
                raise ValueError("Unexpected range")
        elif not (0 <= lba < self.capacity and 0 < count <= (8 if op == 2 else 2048)
                  and lba + count <= self.capacity):
            raise ValueError("Invalid range")
        self.seq += 1
        req = struct.pack("<5I", 0x314f5250, self.seq, op, lba, count)
        packet = req + struct.pack("<I", zlib.crc32(req))
        if self.port.write(packet) != len(packet):
            raise IOError("Incomplete request")
        header = self.port.read(36)
        if len(header) != 36 or zlib.crc32(header[:32]) != int.from_bytes(header[32:], "little"):
            raise IOError("Header checksum")
        magic, seq, status, capacity, blocked, last, length, crc, _ = struct.unpack("<9I", header)
        if magic != 0x31524e50 or seq != self.seq or blocked or status:
            raise RuntimeError(f"Protocol failure status={status} blocked={blocked} last={last}")
        if self.capacity and capacity != self.capacity:
            raise RuntimeError("Card changed")
        if op == 1 and not capacity:
            raise RuntimeError("No card")
        self.capacity = capacity
        if length != (count*512 if op == 2 else 32 if op == 3 else 0):
            raise IOError("Unexpected payload")
        payload = self.port.read(length) if length else b""
        if len(payload) != length or zlib.crc32(payload) != crc:
            raise IOError("Payload checksum")
        return payload

    def read(self, lba, count):
        if not 0 < count <= 2048:
            raise ValueError("Invalid read size")
        data = b"".join(self.request(2, lba+i, min(8, count-i)) for i in range(0, count, 8))
        if hashlib.sha256(data).digest() != self.request(3, lba, count):
            raise IOError("Independent readback mismatch")
        return data
