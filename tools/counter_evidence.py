"""从按时间排列的只读副本提取统计分歧证据。/ Extract counter pair proofs from ordered, trusted snapshot copies."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import zlib


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def sequence(row):
    return int.from_bytes(row[8:16], "little")


def journal(row, magic):
    require(len(row) >= 28 and row[:6] == b"PNJR\1\0" and
            int.from_bytes(row[6:8], "little") + 20 == len(row) and sequence(row) and
            row[16:20] == magic and zlib.crc32(row[:-4]) == int.from_bytes(row[-4:], "little"),
            "Invalid journal")
    if magic == b"PNRB":
        require(len(row) == 188 and row[20:24] == b"\1\0\0\0", "Unknown archive format")
    else:
        require(len(row) == 316 and row[20:24] == b"\2\0\0\0", "Unknown global format")
    return row


def snapshot(root):
    legacy, packed, active = {}, {}, {}
    for file in root.iterdir():
        name = file.name
        if re.fullmatch(r"reading\.[ab]", name):
            active[name] = journal(file.read_bytes(), b"PNRS")
        elif re.fullmatch(r"reading-[0-9a-f]{64}\.[ab]", name):
            row = journal(file.read_bytes(), b"PNRB")
            require(name[8:72] == row[24:56].hex(), "Mismatched archive key")
            legacy[name] = row
        elif re.fullmatch(r"rs[0-7]\.[ab]", name):
            data = file.read_bytes()
            require(16 < len(data) <= 3964 and (len(data)-16) % 188 == 0 and
                    struct.unpack_from("<4sIII", data) ==
                    (b"PNC1", len(data), zlib.crc32(data[16:]), zlib.crc32(data[:12])), "Invalid bucket")
            for offset in range(16, len(data), 188):
                row = journal(data[offset:offset+188], b"PNRB")
                key = "reading-" + row[24:56].hex() + name[-2:]
                require(row[24] % 8 == int(name[2]) and key not in packed, "Invalid bucket key")
                packed[key] = row
    require(len(active) == 2 and abs(sequence(active["reading.a"])-sequence(active["reading.b"])) == 1,
            "Incomplete global journal")
    return legacy, packed, active


def proofs(roots):
    # 仅接受迁移前、迁移中及迁移完成后的证据，来源可信性由操作者单独核验。
    # Require pre-, mid- and post-migration history. Authenticate the snapshot sources separately.
    require(len(roots) >= 3, "Need baseline, intermediate and final snapshots")
    history = [snapshot(path) for path in roots]
    baseline = history[0][0]
    legacy, packed, _ = history[-1]
    require(baseline and not history[0][1] and set(packed) == set(baseline) and
            any(0 < len(p) < len(packed) for _, p, _ in history[1:-1]), "Incomplete migration history")
    for (prev, rows, global_old), (now, new, global_new) in zip(history, history[1:]):
        require(set(now) <= set(prev) and set(rows) <= set(new) and set(now) | set(new) == set(baseline),
                "Unexpected source set")
        require(all(value == baseline[key] for key, value in now.items()), "Legacy branch changed")
        for key, value in global_new.items():
            require(value == global_old[key] or sequence(value) > sequence(global_old[key]), "Global branch changed")
        for key, value in new.items():
            earlier = rows.get(key, baseline[key])
            if earlier != value:
                require(sequence(value) == sequence(earlier)+2 and
                        max(map(sequence, global_new.values())) > max(map(sequence, global_old.values())),
                        "Missing same-slot history")
    result = []
    for key, old in legacy.items():
        row = packed[key]
        if row == old:
            continue
        # 证据绑定槽及两个完整记录，不按大小合并数值。/ Bind the slot and both records, never combine totals.
        pair = b"PNCR\1" + bytes([int(key[-1] == "b"), 0, 0]) + old + row
        result.append(hashlib.sha256(pair).hexdigest())
    require(0 < len(result) <= 32, "Expected 1 to 32 divergent pairs")
    return sorted(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("snapshots", nargs="+", type=Path, help="Extracted progress directories, oldest first")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    hashes = proofs(args.snapshots)
    with args.output.open("x", encoding="ascii", newline="\n") as output:
        output.writelines(line+"\n" for line in hashes)
    print("Exact pairs verified:", len(hashes))


if __name__ == "__main__":
    main()
