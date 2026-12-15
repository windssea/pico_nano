"""本机发布收尾与受限清理。 / Local release verification and allowlisted cleanup."""
import argparse
import collections
import contextlib
import ctypes
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import time
import urllib.request
import zipfile

ROOT = Path("D:/dev/windssea/pico_nano")
VERSION = r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}"
CHAPTER = (r"chapter-(?:abstract|artworks|compositions|designs|editions|editorial|graphics|lettering|manga|press)/"
           r"(?:(?:abstract|allstyles|alternate|art|flat|large|long|polish|proof|revised|sample|slanted|three-pages|upgrade)-)?"
           r"(?:edge-)?(?:epub|txt)-[0-9]{1,2}/frames/(?:apply/|reopen/)?")
PGM = re.compile(rf"(?:{CHAPTER}frame-[0-9]{{4}}|sim-frames/(?:frame-[0-9]{{4}}|feedback-[0-9]{{4}}-(?:press|restore|settle)))\.pgm")
RAW = re.compile(r"idle-(?:book-prepare|first-layout|first-paint|stage-handoff)/"
                 r"(?:actual|actual-v[247]|subset-v[23]|measurement|interrupted|pre-font-fix-interrupted|source-only)/"
                 r"[0-9]+-[0-9]+-(?:fallback|primary)-(?:before|after)/frame-[012]\.raw")
PROMO = "piconano-promo/out/cached-balanced-final/"
PACK = re.compile(r"piconano-promo/node_modules/\.cache/webpack/remotion-production-4\.0\.537/"
                  r"[a-f0-9]{32}/(?:[0-9]+\.pack|index\.pack(?:\.old)?)")
BUILDS = ("cover-open-20261029/host", "cover-open-20261029/sdl", "grid-autolock-20261030/sdl",
          "ready-open-final/final-build", "ready-open-final/formal-build", "resume/baseline-build",
          "resume/baseline-sdl", "speed-validation/baseline-build", "memory-audit/out", "v135-release/board-build")
OBJECT = re.compile(r"(?:esp-idf/[a-zA-Z0-9_-]+/)?CMakeFiles/[\w.-]+\.dir/(?:[\w-]+/)*[\w-]+\.c\.(?:o|obj)")
SOURCE = re.compile(r"ready-open-final/formal-source/(components/pn_[a-z0-9_]+/(?:include/)?pn_[a-z0-9_]+\.[ch])")
STATIC = ("index.html", "app.js", "plan.js", "package.js", "reset.js", "showcase.js", "style.css",
          "vendor/esptool-js-0.5.7/bundle.js")
REPO = "windssea/pico_nano"
MUTEX = "Global\\PicoNanoReleaseCloseout"


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT).decode("utf8").strip()


def safe(path):
    """逐级拒绝链接及重解析点。 / Reject links and reparse points at every level."""
    if not path.is_absolute() or ".." in path.parts:
        raise ValueError(path)
    for part in (*reversed(path.parents), path):
        s = part.lstat()
        if stat.S_ISLNK(s.st_mode) or getattr(s, "st_file_attributes", 0) & 1024:
            raise ValueError(f"link: {part}")
    return s


def walk(root, skipped):
    with os.scandir(root) as entries:
        for e in entries:
            s = e.stat(follow_symlinks=False)
            if stat.S_ISLNK(s.st_mode) or getattr(s, "st_file_attributes", 0) & 1024:
                skipped["link"] += 1
            elif e.is_dir(follow_symlinks=False):
                yield from walk(e.path, skipped)
            elif stat.S_ISREG(s.st_mode):
                yield Path(e.path), s


def keep_versions(names, tags):
    """紧凑名有歧义时全部保留。 / Preserve ambiguous compact aliases."""
    versions = {tag[1:] for tag in tags if re.fullmatch("v" + VERSION, tag)}
    versions.update(n[8:] for n in names if re.fullmatch("release-" + VERSION, n))
    found = {}
    for v in versions:
        short = v.replace(".", "")
        aliases = {f"release-{v}", f"release-{short}", f"v{short}-release"}
        if aliases & names:
            found[v] = aliases & names
    latest = sorted(found, key=lambda v: tuple(map(int, v.split("."))), reverse=True)[:3]
    return {v: sorted(found[v]) for v in latest}


def evidence(paths, root, files):
    """报告可能只记录文件名或帧摘要。 / Reports may cite just a basename or frame digest."""
    cited = set()
    local_frames = {(rel.split("/")[0], rel.rsplit("/", 1)[-1].lower().encode()) for rel in files
                    if rel.endswith((".pgm", ".raw"))}
    for p in paths:
        data = p.read_bytes()
        if data.startswith((b"\xff\xfe", b"\xfe\xff")):
            data = data.decode("utf16").encode()
        data = data.lower()
        refs = set(re.findall(rb"(?<![a-z0-9_-])(?:[0-9a-f]{64}|[a-z0-9_.-]+\.(?:pgm|raw|png|pack|obj|o|c|h))\b", data))
        # 其他试验的同名帧仅限其目录，跨目录引用和摘要始终保护。 / Scope local names, retain cross-references and hashes.
        if p.is_relative_to(root) and not any(x in data for x in (b"chapter-", b"sim-frames", b"idle-")):
            top = p.relative_to(root).parts[0]
            if not top.startswith(("chapter-", "sim-frames", "idle-")):
                refs = {ref for ref in refs if (top, ref) not in local_frames}
        cited.update(refs)
    return cited


def classify(rel, size, builds):
    if size == 831760 and PGM.fullmatch(rel):
        return "pgm"
    if size == 415872 and RAW.fullmatch(rel):
        return "raw"
    if rel.startswith(PROMO) and re.fullmatch(r"frames/[0-9]{6}\.png", rel[len(PROMO):]):
        return "render"
    if PACK.fullmatch(rel):
        return "webpack"
    if SOURCE.fullmatch(rel):
        return "source"
    if rel.endswith((".c.o", ".c.obj")):
        for folder, outputs in builds.items():
            if rel.startswith(folder + "/"):
                item = rel[len(folder)+1:]
                if OBJECT.fullmatch(item) and item in outputs:
                    return "object"


def inspect_candidate(p, kind, refs, archive):
    s = safe(p)
    if (not stat.S_ISREG(s.st_mode) or s.st_nlink != 1 or
            getattr(s, "st_file_attributes", 0) & 7 or time.time() - s.st_mtime < 86400):
        return "linked, protected or recent"
    if p.name.lower().encode() in refs:
        return "cited name"
    with p.open("rb") as f:
        header = f.read(24)
        magic = {"pgm": b"P5\n684 1216\n255\n", "object": b"\x7fELF\x01\x01\x01",
                 "render": b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0\x048\0\0\x07\x80", "webpack": b"wpc\x01"}
        if kind == "object" and header.startswith(b"\x7fELF\x02\x01\x01"):
            magic["object"] = b"\x7fELF"
        if not header.startswith(magic.get(kind, b"")) or (kind == "object" and header[16:18] != b"\1\0"):
            return "format"
        f.seek(0)
        digest = hashlib.file_digest(f, "sha256").hexdigest()
        if digest.encode() in refs:
            return "cited digest"
        if kind == "source":
            name = p.as_posix().split("/formal-source/")[1]
            if archive is None or name not in archive.NameToInfo or hashlib.sha256(archive.read(name)).hexdigest() != digest:
                return "no matching archive"
    return dict(kind=kind, size=s.st_size, mtime=s.st_mtime_ns, inode=s.st_ino, sha256=digest)


def inventory(root, tags, tracked, docs):
    safe(root)
    safe(docs)
    skipped = collections.Counter()
    files = {}
    for p, s in walk(root, skipped):
        files[p.relative_to(root).as_posix()] = s.st_size
    names = {p.name for p in root.iterdir()}
    keep = keep_versions(names, tags)
    protected = {n for aliases in keep.values() for n in aliases}
    if sum(tuple(map(int, v.split("."))) > (1, 3, 5) for v in keep) < 3:
        protected.add("v135-release")
    reports = [p for p, _ in walk(docs, skipped) if p.suffix.lower() in (".md", ".json", ".txt")]
    for rel in files:
        if rel.startswith(("cleanup-audit-", "release-closeout/")) or any(
                part in {"node_modules", ".venv", "venv", ".git", "keys", "signing"} for part in rel.lower().split("/")):
            continue
        if rel.lower().endswith(".md") or re.search(r"(?i)(?:report|evidence|summary|proof|验收|核验|verification|audit|acceptance)[^/]*\.(?:txt|json|jsonl|csv|log|html)$", rel) or (
                rel.startswith(("chapter-", "idle-", "piconano-promo/out/", "sim-frames/")) and
                rel.endswith((".md", ".json", ".txt")) and "/state/" not in rel):
            reports.append(root / rel)
    refs = evidence(reports, root, files)
    builds = {}
    for folder in BUILDS:
        if folder + "/build.ninja" in files and folder + "/CMakeCache.txt" in files:
            builds[folder] = set(re.findall(r"^build ([^ :]+): C_COMPILER", (root / folder / "build.ninja").read_text(
                encoding="utf8", errors="replace"), re.M))
    plan = {}
    with contextlib.ExitStack() as stack:
        archive = None
        source_zip = "ready-open-final/formal-source.zip"
        if source_zip in files:
            archive = stack.enter_context(zipfile.ZipFile(root / source_zip))
        for rel, size in files.items():
            if rel.split("/")[0] in protected:
                skipped["latest"] += 1
                continue
            kind = classify(rel, size, builds)
            if not kind:
                skipped["outside allowlist"] += 1
                continue
            if rel.casefold() in tracked:
                skipped["tracked"] += 1
                continue
            if kind == "render":
                index = int(Path(rel).stem)
                if index > 5609 or PROMO + f"selected/{index:04d}.png" in files:
                    skipped["selected or unknown render"] += 1
                    continue
            try:
                result = inspect_candidate(root / rel, kind, refs, archive)
            except OSError:
                result = "unavailable"
            if isinstance(result, str):
                skipped[result] += 1
            else:
                plan[rel] = result
    return dict(files=len(files), inventory_bytes=sum(files.values()), free=shutil.disk_usage(root).free,
                keep=keep, skipped=skipped, reports=len(reports), candidates=plan)


@contextlib.contextmanager
def exclusive():
    """内核对象随进程释放。 / Kernel lock expires with the process."""
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateMutexW.restype = ctypes.c_void_p
    handle = kernel.CreateMutexW(None, False, MUTEX)
    err = ctypes.get_last_error()
    if not handle:
        raise ctypes.WinError(err)
    try:
        if err == 183:
            raise RuntimeError("closeout already running")
        yield
    finally:
        kernel.CloseHandle(ctypes.c_void_p(handle))


def remove_one(path, row):
    """锁定父目录，独占打开并按同一文件句柄删除。 / Pin parents and delete via the verified exclusive handle."""
    import msvcrt
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.restype = ctypes.c_void_p

    def handle(p, directory):
        access = 0x80 if directory else 0x80010000
        flags = 0x00200000 | (0x02000000 if directory else 0)
        h = kernel.CreateFileW(str(p), access, 3 if directory else 0, None, 3, flags, None)
        if h == ctypes.c_void_p(-1).value:
            raise ctypes.WinError(ctypes.get_last_error())
        return h

    with contextlib.ExitStack() as stack:
        for parent in reversed(path.parents[:-1]):
            h = handle(parent, True)
            stack.callback(kernel.CloseHandle, ctypes.c_void_p(h))
            if parent.lstat().st_file_attributes & 1024:
                raise ValueError("reparse point")
        h = handle(path, False)
        with os.fdopen(msvcrt.open_osfhandle(h, os.O_RDONLY | os.O_BINARY), "rb") as f:
            s = os.fstat(f.fileno())
            if (not stat.S_ISREG(s.st_mode) or s.st_nlink != 1 or path.lstat().st_file_attributes & 1031 or
                    (s.st_size, s.st_mtime_ns, s.st_ino) != (row["size"], row["mtime"], row["inode"]) or
                    hashlib.file_digest(f, "sha256").hexdigest() != row["sha256"]):
                raise ValueError("changed")
            disposition = ctypes.c_int(1)
            if not kernel.SetFileInformationByHandle(ctypes.c_void_p(h), 4, ctypes.byref(disposition), 4):
                raise ctypes.WinError(ctypes.get_last_error())


def save(path, data):
    with path.open("x", encoding="utf8") as f:
        json.dump(data, f, ensure_ascii=False, indent=1)
        f.flush()
        os.fsync(f.fileno())


def apply(root, plan, tracked, report, journal):
    safe(root)
    safe(journal.parent)
    with journal.open("x", encoding="utf8") as log:
        for rel, row in plan.items():
            p = root / rel
            if not p.is_relative_to(root) or ".." in p.parts or rel.casefold() in tracked or p.relative_to(root).as_posix() != rel:
                raise ValueError(rel)
            try:
                if row["kind"] == "source":
                    archive = root / "ready-open-final/formal-source.zip"
                    safe(archive)
                    with zipfile.ZipFile(archive) as z:
                        if hashlib.sha256(z.read(SOURCE.fullmatch(rel)[1])).hexdigest() != row["sha256"]:
                            raise ValueError("archive changed")
                remove_one(p, row)
            except (OSError, ValueError) as exc:
                report["errors"][rel] = str(exc)
                continue
            report["deleted"] += 1
            report["bytes"] += row["size"]
            category = report["classes"].setdefault(row["kind"], {"count": 0, "bytes": 0})
            category["count"] += 1
            category["bytes"] += row["size"]
            log.write(rel + "\n")
            log.flush()


def tracked_files():
    return {s.removeprefix("build-dev/").casefold() for s in git("ls-files", "-z", "--", "build-dev").split("\0")}


def fetch(url):
    with urllib.request.urlopen(url, timeout=120) as response:
        if response.status != 200 or not response.url.startswith("https://"):
            raise ValueError(url)
        return response.read()


def verify(tag):
    """以已验证的发行包为准，匿名回读两处交付。 / Compare public downloads to the verified bundle."""
    import sync_gitee_release
    latest = json.loads(fetch(f"https://api.github.com/repos/{REPO}/releases/latest"))
    if latest["tag_name"] != tag or latest["draft"] is not False or latest["prerelease"] is not False:
        raise ValueError("not latest stable")
    bundle = sync_gitee_release.read_bundle(ROOT, tag)
    if len(bundle.assets) != 6 or sorted(a.name for a in bundle.assets) != sorted(a["name"] for a in latest["assets"]):
        raise ValueError("unexpected GitHub assets")
    urls = {f"https://github.com/{REPO}/releases/download/{tag}/{a.name}": a.content for a in bundle.assets}
    web = next(a.content for a in bundle.assets if a.name.startswith("PicoNano-web-installer-"))
    with zipfile.ZipFile(io.BytesIO(web)) as z:
        key = tag[1:] + "+" + bundle.source_commit[:7]
        modes = json.loads(z.read("firmware/manifest.json"))["releases"]
        if len(modes) != 2 or {r["mode"] for r in modes} != {"app-only", "full"}:
            raise ValueError("unexpected installer modes")
        pages = {"firmware/manifest.json", *STATIC}
        for mode in modes:
            folder = f"firmware/{key}" + ("-full/" if mode["mode"] == "full" else "/")
            if mode["path"] != folder or mode["commit"] != bundle.source_commit:
                raise ValueError("installer mismatch")
            for entry in mode["files"].values():
                name = folder + entry["name"]
                if ".." in name or not re.fullmatch(r"(?:first-install/)?[\w.-]+\.bin", entry["name"]):
                    raise ValueError(name)
                binary = z.read(name)
                if len(binary) != entry["size"] or hashlib.sha256(binary).hexdigest() != entry["sha256"]:
                    raise ValueError("installer hash mismatch: " + name)
                pages.add(name)
        if len(pages) != 18:
            raise ValueError("incomplete installer")
        for name in sorted(pages):
            urls["https://windssea.github.io/pico_nano/" + name] = z.read(name)
            if name in STATIC and z.read(name) != subprocess.check_output(
                    ["git", "show", f"{tag}:installer/{name}"], cwd=ROOT):
                raise ValueError("installer differs from release tag: " + name)
    checks = {}
    for url, expected in urls.items():
        if fetch(url) != expected:
            raise ValueError("download mismatch: " + url)
        checks[url] = hashlib.sha256(expected).hexdigest()
    return checks


def closeout(tag, preview):
    if not re.fullmatch("v" + VERSION, tag):
        raise ValueError("expected vMAJOR.MINOR.PATCH")
    if os.name != "nt" or Path(__file__).absolute().parent.parent != ROOT or Path.cwd() != ROOT:
        raise ValueError("run from the designated local main checkout")
    root = ROOT / "build-dev"
    safe(root)
    safe(ROOT / "docs")
    if git("branch", "--show-current") != "main" or Path(git("rev-parse", "--show-toplevel")) != ROOT:
        raise ValueError("expected local main")
    with exclusive():
        folder = root / "release-closeout"
        folder.mkdir(exist_ok=True)
        safe(folder)
        out = folder / f"{tag}-{time.time_ns()}"
        out.mkdir()
        safe(out)
        print(out, flush=True)
        report = dict(tag=tag, preview=preview, stage="verification", errors={}, deleted=0, bytes=0, classes={})
        try:
            if not preview:
                report["verified"] = verify(tag)
                save(out / "verified.json", report["verified"])
            report["stage"] = "inventory"
            data = inventory(root, git("tag").splitlines(), tracked_files(), ROOT / "docs")
            save(out / "manifest.json", data)
            plan = data.pop("candidates")
            report.update(data, planned=len(plan), planned_bytes=sum(item["size"] for item in plan.values()))
            if not preview:
                report["stage"] = "cleanup"
                apply(root, plan, tracked_files(), report, out / "deleted.txt")
            report["free_after"] = shutil.disk_usage(root).free
            report["stage"] = "partial" if report["errors"] else ("preview" if preview else "complete")
        except Exception as exc:
            report["failure"] = str(exc)
            raise
        finally:
            safe(out)
            save(out / "report.json", report)
            print(report["stage"], report.get("planned"), report["deleted"], report["bytes"], len(report["errors"]))
        return int(bool(report["errors"]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tag")
    parser.add_argument("--preview", action="store_true", help="Offline inventory only")
    args = parser.parse_args()
    raise SystemExit(closeout(args.tag, args.preview))
