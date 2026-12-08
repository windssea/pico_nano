"""构建并校验 PicoNano 可再分发补字字体包（ZIP 含字体文件与完整许可协议）及清单。
Build and verify deterministic, redistributable PicoNano font packs (ZIP with TTF/OTF + full license) and manifest."""
import argparse
import hashlib
import io
import json
import pathlib
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
MANIFEST_REL = pathlib.Path("assets/fonts/packs-manifest.json")
ZIP_FIXED_TIME = (2026, 1, 1, 0, 0, 0)

# 仓库内已合法授权的可再分发补字字体定义（均保留原始许可文件）。
# Curated redistributable fallback font specs already licensed in this repository (always bundled with full license text).
FONT_PACK_SPECS = (
    {
        "id": "harmonyos-sans-sc",
        "zip_name": "PicoNano-font-harmonyos-sc.zip",
        "name": "HarmonyOS_Sans_SC_Regular.ttf",
        "stem": "HarmonyOS Sans SC 完整中文字库",
        "subtitle": "全字集系统与阅读补字 · 含简繁与完整标点符号",
        "description": "下载后自动用于系统与阅读缺字兜底，也可在字体管理中选用",
        "path": "assets/fonts/HarmonyOS_Sans_SC_Regular.ttf",
        "license": "HarmonyOS Sans 许可协议",
        "license_path": "assets/fonts/HarmonyOS_Sans_LICENSE.txt",
        "source": "Huawei HarmonyOS Sans",
        "role": "system-fallback",
    },
)


def build_deterministic_zip(entries):
    """写出固定时间戳与排序条目的可复现 ZIP 字节串。
    Build deterministic ZIP bytes with fixed timestamps and sorted entries."""
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
        for arcname, payload in sorted(entries, key=lambda pair: pair[0]):
            info = zipfile.ZipInfo(arcname, date_time=ZIP_FIXED_TIME)
            info.create_system = 3
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            archive.writestr(info, payload)
    return buf.getvalue()


def build_font_pack_entries(root=ROOT):
    """校验仓库字体与许可文件，返回清单记录列表与可复现 ZIP 字节字典。
    Validate repository font & license files and return (records, zip_bytes_by_name)."""
    records = []
    packs = {}
    for spec in FONT_PACK_SPECS:
        font_path = root / spec["path"]
        license_path = root / spec["license_path"]
        if not font_path.is_file():
            raise FileNotFoundError(f"Missing font source: {font_path}")
        if not license_path.is_file():
            raise FileNotFoundError(f"Missing font license: {license_path}")
        font_data = font_path.read_bytes()
        license_data = license_path.read_bytes()
        if len(font_data) < 4 or font_data[:4] not in (b"\x00\x01\x00\x00", b"OTTO", b"true", b"ttcf"):
            raise ValueError(f"Invalid SFNT header in font: {font_path}")
        font_sha = hashlib.sha256(font_data).hexdigest()
        license_sha = hashlib.sha256(license_data).hexdigest()
        zip_bytes = build_deterministic_zip([
            (font_path.name, font_data),
            (license_path.name, license_data),
        ])
        zip_sha = hashlib.sha256(zip_bytes).hexdigest()
        packs[spec["zip_name"]] = zip_bytes
        records.append({
            "id": spec["id"],
            "name": spec["name"],
            "stem": spec["stem"],
            "subtitle": spec["subtitle"],
            "description": spec["description"],
            "ext": font_path.suffix.lower().lstrip("."),
            "path": spec["path"],
            "size": len(font_data),
            "sha256": font_sha,
            "license": spec["license"],
            "license_path": spec["license_path"],
            "license_sha256": license_sha,
            "source": spec["source"],
            "role": spec["role"],
            "zip_name": spec["zip_name"],
            "zip_size": len(zip_bytes),
            "zip_sha256": zip_sha,
        })
    return records, packs


def read_font_packs_manifest(root=ROOT):
    """读取并严格校验 assets/fonts/packs-manifest.json（不存在时返回空列表与空字典）。
    Read and strictly validate assets/fonts/packs-manifest.json (returns empty when absent)."""
    manifest_path = root / MANIFEST_REL
    if not manifest_path.is_file():
        return [], {}
    raw = json.loads(manifest_path.read_text(encoding="utf-8"))
    if not isinstance(raw, dict) or raw.get("schema") != 1 or not isinstance(raw.get("fonts"), list):
        raise ValueError(f"Invalid font packs manifest: {manifest_path}")
    records = []
    packs = {}
    for item in raw["fonts"]:
        font_rel = item.get("path", "")
        lic_rel = item.get("license_path", "")
        zip_name = item.get("zip_name", "")
        if not font_rel.startswith("assets/fonts/") or ".." in font_rel or "\\" in font_rel:
            raise ValueError(f"Invalid font path in manifest: {font_rel}")
        if not lic_rel.startswith("assets/fonts/") or ".." in lic_rel or "\\" in lic_rel:
            raise ValueError(f"Invalid license path in manifest: {lic_rel}")
        if not zip_name or "/" in zip_name or "\\" in zip_name or not zip_name.endswith(".zip"):
            raise ValueError(f"Invalid font pack archive name: {zip_name}")
        font_file = root / font_rel
        lic_file = root / lic_rel
        if not font_file.is_file():
            raise ValueError(f"Missing curated font file: {font_file}")
        if not lic_file.is_file():
            raise ValueError(f"Missing curated font license: {lic_file}")
        font_data = font_file.read_bytes()
        lic_data = lic_file.read_bytes()
        font_sha = hashlib.sha256(font_data).hexdigest()
        lic_sha = hashlib.sha256(lic_data).hexdigest()
        if len(font_data) != item.get("size") or font_sha != item.get("sha256"):
            raise ValueError(f"Font checksum mismatch for {font_rel}")
        if lic_sha != item.get("license_sha256"):
            raise ValueError(f"License checksum mismatch for {lic_rel}")
        zip_bytes = build_deterministic_zip([
            (font_file.name, font_data),
            (lic_file.name, lic_data),
        ])
        zip_sha = hashlib.sha256(zip_bytes).hexdigest()
        # 不同平台/zlib 版本对同一原文的 DEFLATE 字节流可能存在细微差异；以原文与许可 SHA-256 为跨平台真源，动态回填当前构建的 ZIP 大小与摘要。
        # Raw font & license SHA-256 are the cross-platform truth; update zip_size/zip_sha256 from the freshly built deterministic archive.
        resolved = dict(item)
        resolved["zip_size"] = len(zip_bytes)
        resolved["zip_sha256"] = zip_sha
        packs[zip_name] = zip_bytes
        records.append(resolved)
    return records, packs


def write_manifest(root=ROOT):
    """生成并写入 assets/fonts/packs-manifest.json。 / Generate and write assets/fonts/packs-manifest.json."""
    records, packs = build_font_pack_entries(root)
    doc = {"schema": 1, "fonts": records}
    target = root / MANIFEST_REL
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return doc, packs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=pathlib.Path, help="Optional directory to emit deterministic font pack ZIPs")
    parser.add_argument("--write-manifest", action="store_true", help="Write assets/fonts/packs-manifest.json")
    parser.add_argument("--verify", action="store_true", help="Verify assets/fonts/packs-manifest.json against disk")
    args = parser.parse_args()

    if args.verify:
        records, packs = read_font_packs_manifest(ROOT)
        if not records:
            raise SystemExit(f"No font packs recorded in {ROOT / MANIFEST_REL}")
        print(f"Verified {len(records)} font pack(s): {', '.join(sorted(packs))}")
        return 0

    if args.write_manifest:
        doc, packs = write_manifest(ROOT)
        print(f"Wrote {ROOT / MANIFEST_REL} ({len(doc['fonts'])} font pack(s))")
    else:
        records, packs = build_font_pack_entries(ROOT)
        doc = {"schema": 1, "fonts": records}

    if args.out:
        out = args.out.resolve()
        out.mkdir(parents=True, exist_ok=True)
        for name, data in sorted(packs.items()):
            dest = out / name
            dest.write_bytes(data)
            print(f"Built {dest} ({len(data)} B, sha256={hashlib.sha256(data).hexdigest()})")
        (out / "packs-manifest.json").write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
