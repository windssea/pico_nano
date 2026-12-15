"""只读 FAT32 已分配簇捕获与离线验证。/ Read-only FAT32 allocated-cluster capture and offline verification."""
from pathlib import Path
import hashlib
import json
import struct


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def geometry(mbr, boot, capacity):
    """限定单分区双 FAT32 表。/ Accept a single partition with two FAT32 copies."""
    require(len(mbr) == len(boot) == 512 and mbr[510:] == boot[510:] == b"\x55\xaa", "Invalid boot sectors")
    parts = [at for at in range(446, 510, 16) if mbr[at+4]]
    require(len(parts) == 1 and mbr[parts[0]+4] in (11, 12), "Expected one FAT32 partition")
    start, span = struct.unpack_from("<II", mbr, parts[0]+8)
    bps, spc, reserved, copies = struct.unpack_from("<HBHB", boot, 11)
    total, fat_size = struct.unpack_from("<II", boot, 32)
    root = struct.unpack_from("<I", boot, 44)[0]
    require(0 < start and start+span == capacity and total == span, "Unexpected partition layout")
    require(bps == 512 and spc in (1, 2, 4, 8, 16, 32, 64, 128) and reserved and copies == 2 and
            boot[17:21] == bytes(4) and boot[22:24] == bytes(2), "Unsupported geometry")
    fat = start+reserved
    data = fat+copies*fat_size
    count, tail = divmod(capacity-data, spc)
    require(65525 <= count <= min(0xffffff5, fat_size*128-2) and 2 <= root < count+2 and not tail,
            "Unsupported cluster bounds")
    return dict(start=start, span=span, capacity=capacity, spc=spc, fat=fat, fatsz=fat_size,
                data=data, count=count, root=root)


def allocated(prefix, meta):
    """包含未被目录引用的已分配簇。/ Include allocated clusters not reachable from directories."""
    require(len(prefix) == 512*meta["data"], "Truncated card metadata")
    at = 512*meta["fat"]
    n = 512*meta["fatsz"]
    require(prefix[at:at+n] == prefix[at+n:at+2*n], "FAT copies disagree")
    values = struct.unpack_from(f"<{meta['count']+2}I", prefix, at)
    require(values[1] & 0xc000000 == 0xc000000, "Dirty FAT or recorded I/O error")
    used = set()
    for i, word in enumerate(values[2:], 2):
        value = word & 0xfffffff
        if value:
            require(value >= 0xffffff8 or 2 <= value < len(values), "Invalid or bad cluster")
            used.add(i)
    require(meta["root"] in used, "Unallocated root")
    return used


def digest(data):
    return hashlib.sha256(data).hexdigest()


def capture(reader, destination):
    """从已认证的 RAM 探针会话导出新目录，不复用旧结果。/ Export an authenticated RAM session to a new directory."""
    root = Path(destination)
    root.mkdir()
    reader.request(1)
    mbr = reader.read(0, 1)
    slots = [at for at in range(446, 510, 16) if mbr[at+4]]
    require(len(slots) == 1, "Unexpected partition count")
    first = struct.unpack_from("<I", mbr, slots[0]+8)[0]
    boot = reader.read(first, 1)
    meta = geometry(mbr, boot, reader.capacity)
    require(meta["data"] <= 262144, "Metadata exceeds capture limit")
    prefix = bytearray()
    for start in range(0, meta["data"], 2048):
        prefix.extend(reader.read(start, min(2048, meta["data"]-start)))
    require(prefix[:512] == mbr and prefix[first*512:first*512+512] == boot, "Unstable boot records")
    used = sorted(allocated(prefix, meta))
    (root/"metadata.bin").write_bytes(prefix)
    (root/"meta.json").write_text(json.dumps(meta), encoding="ascii")
    blocks = root/"verified"
    blocks.mkdir()
    i = 0
    with (root/"manifest.jsonl").open("x", encoding="ascii") as manifest:
        while i < len(used):
            k, n = used[i], 1
            while i+n < len(used) and used[i+n] == k+n and (n+1)*meta["spc"] <= 2048:
                n += 1
            data = reader.read(meta["data"]+(k-2)*meta["spc"], n*meta["spc"])
            (blocks/f"{k:08d}-{n:02d}.bin").write_bytes(data)
            print(json.dumps([k, n, digest(data)]), file=manifest, flush=True)
            i += n
    for start in range(0, meta["data"], 2048):
        n = min(2048, meta["data"]-start)
        require(reader.request(3, start, n).hex() == digest(prefix[start*512:(start+n)*512]),
                "Metadata changed during capture")
    result = verify(root)
    (root/"complete.json").write_text(json.dumps(result), encoding="ascii")
    return result


def verify(root):
    """验证本地所有范围、双 FAT、已分配簇覆盖，不访问设备。/ Verify local ranges, FAT copies and coverage without device access."""
    root = Path(root)
    meta = json.loads((root/"meta.json").read_text(encoding="ascii"))
    prefix = (root/"metadata.bin").read_bytes()
    first = meta["start"]*512
    require(meta == geometry(prefix[:512], prefix[first:first+512], meta["capacity"]), "Geometry mismatch")
    remaining = allocated(prefix, meta)
    count = len(remaining)
    entries = []
    for line in (root/"manifest.jsonl").read_text(encoding="ascii").splitlines():
        k, n, sha = json.loads(line)
        require(0 < n*meta["spc"] <= 2048 and k in remaining, "Invalid range")
        entries.append((k, n, sha, root/"verified"/f"{k:08d}-{n:02d}.bin"))
    # 也接受先独立读取目录簇的导出。/ Also support directory-first captures with separately read clusters.
    for f in root.glob("dir-*"):
        entries.append((int(f.name[4:]), 1, digest(f.read_bytes()), f))
    proof = hashlib.sha256(prefix)
    for k, n, sha, path in sorted(entries):
        for i in range(k, k+n):
            require(i in remaining, "Unexpected or duplicate cluster")
            remaining.remove(i)
        data = path.read_bytes()
        require(len(data) == n*meta["spc"]*512 and digest(data) == sha, "Range verification failed")
        proof.update(struct.pack("<II", k, n)+bytes.fromhex(sha))
    require(not remaining, "Missing allocated clusters")
    result = dict(clusters=count, meta=digest(prefix), sha=proof.hexdigest())
    if (root/"complete.json").exists():
        require(result == json.loads((root/"complete.json").read_text(encoding="ascii")), "Snapshot changed")
    return result
