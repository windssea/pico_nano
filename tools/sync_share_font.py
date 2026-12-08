"""Add the verified font bundles to the existing share-assets release. / 增补已校验的字体附件。"""
import json
import os
from pathlib import Path

from sync_gitee_release import API, Asset, list_pages, verify_asset

ROOT = Path(__file__).resolve().parents[1]
PACKS = ROOT / "assets/share-packs"
RELEASE = "/repos/windssea/pico_nano/releases"
FONT = "HarmonyOS_Sans_SC_Regular.ttf"


def main():
    # 固定四个文件和摘要清单；重新运行只读回已存在的同名项。 / Pin the payload and verify existing names on retry.
    assets = [Asset(name, (PACKS / name).read_bytes()) for name in
              ("PicoNano-font-harmonyos-sc.zip", "PicoNano-share-font.zip")]
    assets.extend((Asset(FONT, (ROOT / "assets/fonts" / FONT).read_bytes()),
                   Asset("share-manifest.json", (ROOT / "assets/share/manifest.json").read_bytes()),
                   Asset("SHA256SUMS", (PACKS / "SHA256SUMS").read_bytes())))
    sums = dict(reversed(line.split("  ")) for line in assets[-1].content.decode().splitlines())
    for asset in assets[:-1]:
        if sums[asset.name] != asset.sha256:
            raise ValueError(f"Local checksum mismatch for {asset.name}")
    api = API("https://gitee.com/api/v5", os.environ["GITEE_TOKEN"])
    release = api.request(RELEASE + "/tags/share-assets")
    if not release or release["id"] != 1374543 or release["tag_name"] != "share-assets":
        raise ValueError("Expected existing share-assets release")
    endpoint = RELEASE + "/1374543/attach_files"
    existing = list_pages(api, endpoint, "attachment")
    allowed = set(sums) | {"SHA256SUMS"}
    if any(item["name"] not in allowed for item in existing):
        raise ValueError("Remote inventory changed since preflight")
    # 冲突时停止并保留旧附件。 / Abort on conflicting data and keep original attachments.
    for asset in assets:
        matches = [item for item in existing if item["name"] == asset.name]
        if len(matches) > 1:
            raise ValueError(f"Duplicate attachment: {asset.name}")
        if matches:
            verify_asset(asset, matches[0])
    for asset in assets:
        if not any(item["name"] == asset.name for item in existing):
            print(f"Add {asset.name} ({len(asset.content)} bytes)", flush=True)
            verify_asset(asset, api.request(endpoint, "POST", attachment=asset))
    report = ROOT / "build-dev/gitee-share-mirror.json"
    report.parent.mkdir(exist_ok=True)
    report.write_text(json.dumps({a.name: a.sha256 for a in assets}, indent=2))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError) as exc:
        raise SystemExit(f"Font sync stopped: {exc}") from None
