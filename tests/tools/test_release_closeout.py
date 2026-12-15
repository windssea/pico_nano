"""隔离文件系统夹具。 / Isolated filesystem fixtures."""
import hashlib
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import release_closeout as rc

FRAME = b"P5\n684 1216\n255\n" + bytes(831744)


class Cleanup(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve() / "build-dev"
        mutex = patch.object(rc, "MUTEX", "Local\\PicoNanoTest" + self.root.parent.name)
        mutex.start()
        self.addCleanup(mutex.stop)
        self.docs = self.root.parent / "docs"
        self.docs.mkdir()
        self.frame = self.put("sim-frames/frame-0001.pgm", FRAME)

    def put(self, name, data):
        p = self.root / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
        os.utime(p, (1600000000, 1600000000))
        return p

    def plan(self, tracked=()):
        return rc.inventory(self.root, [], tracked, self.docs)["candidates"]

    def test_protected(self):
        self.put("sim-frames/frame-0002.pgm", bytes(len(FRAME)))
        self.put("chapter-user/frames/frame-0001.pgm", FRAME)
        self.put("release-143/sim-frames/frame-0001.pgm", FRAME)
        self.put("sim-frames/backup.raw", bytes(415872))
        self.assertFalse(self.plan({"sim-frames/frame-0001.pgm"}))
        report = self.docs / "acceptance.md"
        report.write_text("frame-0001.pgm")
        self.assertFalse(self.plan())
        report.write_text(hashlib.sha256(FRAME).hexdigest())
        self.assertFalse(self.plan())
        report.write_text("")
        os.link(self.frame, self.root / "backup")
        self.assertFalse(self.plan())

    def test_aliases(self):
        names = {"release-139", "v138-release", "release-1.3.10", "release-1310", "release-140"}
        self.assertEqual(rc.keep_versions(names, ["v1.3.8", "v1.3.9", "v1.4.0", "v1.5.0-rc"]),
                         {"1.4.0": ["release-140"], "1.3.10": ["release-1.3.10", "release-1310"],
                          "1.3.9": ["release-139"]})

    @unittest.skipUnless(os.name == "nt", "Windows handles")
    def test_delete_and_repeat(self):
        raw = self.put("idle-first-layout/actual-v2/0-0-primary-before/frame-0.raw", bytes(415872))
        self.put("sim-frames/frame-0003.pgm", FRAME)
        plan = self.plan()
        self.assertEqual(len(plan), 3)
        with rc.exclusive(), self.assertRaises(RuntimeError):
            with rc.exclusive():
                self.fail()
        row = plan["sim-frames/frame-0001.pgm"]
        with self.frame.open("rb"), self.assertRaises(OSError):
            rc.remove_one(self.frame, row)
        self.frame.write_bytes(b"changed")
        report = dict(errors={}, deleted=0, bytes=0, classes={})
        rc.apply(self.root, plan, set(), report, self.root / "journal")
        self.assertEqual(report["deleted"], 2, report)
        self.assertEqual(len(report["errors"]), 1)
        self.assertFalse(raw.exists())
        self.assertEqual(self.frame.read_bytes(), b"changed")
        self.assertFalse(self.plan())

    def test_failure(self):
        with patch.object(rc, "fetch", return_value=b'{"tag_name":"v1.4.3","draft":false,"prerelease":true}'):
            with self.assertRaises(ValueError):
                rc.verify("v1.4.3")

    def test_archive_and_evidence(self):
        import zipfile
        source = "components/pn_reader/pn_example.c"
        self.put("ready-open-final/formal-source/" + source, b"copy")
        self.assertEqual(len(self.plan()), 1)
        with zipfile.ZipFile(self.root / "ready-open-final/formal-source.zip", "w") as archive:
            archive.writestr(source, b"copy")
        self.assertEqual(len(self.plan()), 2)
        self.put("ready-open-final/formal-source/" + source, b"changed")
        self.assertEqual(len(self.plan()), 1)
        self.put("history/REPORT.md", b"sim-frames/frame-0001.pgm")
        self.assertFalse(self.plan())

    def test_link(self):
        external = self.docs / "frame-0002.pgm"
        external.write_bytes(FRAME)
        link = self.root / "chapter-press"
        if os.name == "nt":
            import subprocess
            subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                            "New-Item -ItemType Junction -Path $env:TEST_LINK -Target $env:TEST_TARGET"],
                           env=dict(os.environ, TEST_LINK=str(link), TEST_TARGET=str(self.docs)),
                           check=True, capture_output=True)
            self.addCleanup(link.rmdir)
        else:
            link.symlink_to(self.docs, target_is_directory=True)
        self.assertEqual(len(self.plan()), 1)
        with self.assertRaises(ValueError):
            rc.safe(link / external.name)

    @unittest.skipUnless(os.name == "nt", "Windows handles")
    def test_closeout_gates(self):
        with (patch.object(rc, "ROOT", self.root.parent),
              patch.object(rc, "__file__", str(self.root.parent / "tools" / "release_closeout.py")),
              patch.object(Path, "cwd", return_value=self.root.parent),
              patch.object(rc, "git", side_effect=lambda *a: {"branch": "main", "rev-parse": str(self.root.parent)}.get(a[0], "")),
              patch.object(rc, "verify") as verify):
            with self.assertRaises(ValueError):
                rc.closeout("v1.4.4-rc", False)
            rc.closeout("v1.4.4", True)
            verify.assert_not_called()
            verify.side_effect = ValueError("Pages mismatch")
            with self.assertRaises(ValueError):
                rc.closeout("v1.4.4", False)
            self.assertTrue(self.frame.exists())
            verify.side_effect = None
            verify.return_value = {"fixture": "ok"}
            rc.closeout("v1.4.4", False)
            self.assertFalse(self.frame.exists())
            rc.closeout("v1.4.4", False)
            import json
            reports = [json.loads(p.read_bytes()) for p in self.root.glob("release-closeout/*/report.json")]
            self.assertEqual(sorted(r["bytes"] for r in reports), [0, 0, 0, len(FRAME)])

    def test_public_downloads(self):
        import io
        import json
        import zipfile
        import sync_gitee_release as mirror
        commit = "a" * 40
        tag = "v1.4.3"
        site = {name: b"page" for name in rc.STATIC}
        modes = []
        for mode, count in (("app-only", 3), ("full", 6)):
            folder = "firmware/1.4.3+aaaaaaa" + ("-full/" if mode == "full" else "/")
            files = {}
            for i in range(count):
                name = f"p{i}.bin"
                site[folder + name] = b"bin"
                files[i] = dict(name=name, size=3, sha256=hashlib.sha256(b"bin").hexdigest())
            modes.append(dict(mode=mode, commit=commit, path=folder, files=files))
        site["firmware/manifest.json"] = json.dumps(dict(releases=modes)).encode()
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as archive:
            for name, data in site.items():
                archive.writestr(name, data)
        assets = {"PicoNano-web-installer-aaaaaaa.zip": buf.getvalue(), **{f"a{i}": b"x" for i in range(5)}}
        bundle = mirror.Bundle(tag, commit, tuple(mirror.Asset(k, v) for k, v in assets.items()))

        def fetch(url):
            if url.endswith("/latest"):
                return json.dumps(dict(tag_name=tag, draft=False, prerelease=False,
                                       assets=[dict(name=k) for k in assets])).encode()
            if "github.io" in url:
                return site[url.split("/pico_nano/")[1]]
            return assets[url.split("/")[-1]]

        with (patch.object(mirror, "read_bundle", return_value=bundle), patch.object(rc, "fetch", fetch),
              patch.object(rc.subprocess, "check_output", return_value=b"page")):
            self.assertEqual(len(rc.verify(tag)), 24)
            site["index.html"] = b"old"
            with self.assertRaises(ValueError):
                rc.verify(tag)
            assets["a1"] = b"wrong"
            with self.assertRaises(ValueError):
                rc.verify(tag)
