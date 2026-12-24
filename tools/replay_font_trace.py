"""匿名光栅序列的容量模型。 / Capacity model for anonymous glyph traces."""
import argparse
import collections
import json
from pathlib import Path


def events(lines):
    for line in lines:
        if "PNGLYPH " not in line:
            continue
        fields = line.split("PNGLYPH ", 1)[1].split()
        if len(fields) != 15:
            raise ValueError(line)
        origin, anchor, face, cp, px, weight, clarity, delta, result, slot, w, h, fmt, charge, header = fields
        yield (origin, tuple(map(int, (face, cp, px, weight, clarity))), int(delta),
               result, int(w), int(h), int(fmt), int(header))


def observed(lines):
    """按真实槽及驱逐标志区分重建。 / Attribute actual rebuilds from slot eviction events."""
    seen, variants, slots, lost = set(), set(), {}, {}
    counts = collections.Counter()
    origins = collections.Counter()
    for line in lines:
        if "PNDROP " in line:
            face = int(line.split("PNDROP ", 1)[1].split()[0])
            for slot in list(slots):
                if slot[0] == face:
                    lost[slots.pop(slot)] = "reclaimed"
        elif "PNEVICT " in line:
            face, index, why = line.split("PNEVICT ", 1)[1].split()
            key = slots.pop((int(face), int(index)), None)
            if key:
                lost[key] = why
        elif "PNGLYPH " in line:
            origin, base, delta, result, *_ = next(events([line]))
            key = (*base, delta)
            slot = (base[0], int(line.split("PNGLYPH ", 1)[1].split()[9]))
            origins[origin] += 1
            why = ("hit" if result == "hit" else "first" if base not in seen else
                   "phase" if key not in variants else lost.get(key, "rebuild"))
            counts[why] += 1
            seen.add(base)
            variants.add(key)
            if result == "not_inserted":
                lost[key] = result
            else:
                if slot in slots and slots[slot] != key:
                    lost[slots[slot]] = "set_conflict"
                slots[slot] = key
                lost.pop(key, None)
    misses = sum(counts.values()) - counts["hit"]
    return dict(origins=dict(origins), counts=dict(counts), misses=misses,
                miss_share={k: round(v / misses, 6) for k, v in counts.items() if k != "hit"})


def replay(trace, capacity, sets, snap, pack, unlimited=False):
    counts = collections.Counter()
    reasons = {}
    seen, variants = set(), set()
    cache = collections.OrderedDict()
    used = 0
    for origin, base, delta, result, width, height, fmt, header in trace:
        phase = 0 if snap and origin != "width_warm" else delta
        key = (*base, phase)
        face, cp, px, *_ = base
        hash32 = (cp * 2654435761 ^ px * 40503 ^ (phase + 64) * 2246822519) & 0xffffffff
        group = (face, (hash32 ^ (hash32 >> 15)) % sets)
        if key in cache:
            cache.move_to_end(key)
            counts["hit"] += 1
            continue
        reason = ("first" if base not in seen else "phase" if key not in variants
                  else reasons.get(key, "rebuild"))
        counts[reason] += 1
        seen.add(base)
        variants.add(key)
        size = header + width * height
        if pack and fmt:
            size = header + (width + 1) // 2 * height + (16 if fmt == 2 else 0)
        if not unlimited:
            if result == "not_inserted" or size > capacity:
                reasons[key] = "not_inserted"
                continue
            members = [k for k, (_, bucket) in cache.items() if bucket == group]
            if len(members) >= 8:
                victim = members[0]
                reasons[victim] = "set_conflict"
                used -= cache.pop(victim)[0]
            while used + size > capacity:
                victim, (cost, _) = cache.popitem(last=False)
                reasons[victim] = "self_lru" if victim[0] == face else "cross_face_lru"
                used -= cost
        cache[key] = size, group
        used += size
    misses = len(trace) - counts["hit"]
    return dict(requests=len(trace), misses=misses, counts=dict(counts),
                miss_share={k: round(v / misses, 6) for k, v in counts.items() if k != "hit"})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    parser.add_argument("--capacity", type=int, default=704 * 1024)
    parser.add_argument("--sets", type=int, choices=(128, 256), default=256)
    args = parser.parse_args()
    lines = args.path.read_text(encoding="utf-8", errors="replace").splitlines()
    data = list(events(lines))
    if not data:
        parser.error("No PNGLYPH records")
    models = {name: replay(data, args.capacity, args.sets, *flags) for name, flags in
                      [("original", (False, False)), ("zero", (True, False)),
                       ("lossless", (True, True)), ("infinite", (False, False, True))]}
    print(json.dumps({"observed": observed(lines), **models}, indent=2))


if __name__ == "__main__":
    main()
