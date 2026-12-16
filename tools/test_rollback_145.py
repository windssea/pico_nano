"""在私有临时目录运行原版与当前版的交替读写。/ Alternate stock and current storage in a disposable directory."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TAG = "4b5970f8b341cc108007f9f18bea1049337bf704"


def build(work, name, source):
    """同一夹具分别链接两个独立核心。/ Link the same fixture against two independent cores."""
    folder = work / name
    subprocess.run(["cmake", "-S", work, "-B", folder, "-G", "Ninja",
                    f"-DPN_ROOT={source}", f"-DPN_CURRENT={int(source == ROOT)}", "-DPN_SANITIZERS=ON",
                    f"-DFIXTURE={ROOT / 'tests/host/rollback_145.c'}"], check=True)
    subprocess.run(["cmake", "--build", folder, "--target", "roundtrip"], check=True)
    return folder / "roundtrip"


def main():
    commit = subprocess.check_output(["git", "rev-parse", "v1.4.5^{commit}"], cwd=ROOT, text=True).strip()
    if commit != TAG:
        raise RuntimeError("Unexpected v1.4.5 commit")
    with tempfile.TemporaryDirectory(prefix="pn-rollback-") as temp:
        work = Path(temp)
        stock = work / "stock"
        stock.mkdir()
        archive = work / "stock.tar"
        subprocess.run(["git", "archive", "-o", archive, TAG, "components", "assets", "cmake", "tools", "main"],
                       cwd=ROOT, check=True)
        subprocess.run(["tar", "-xf", archive, "-C", stock], check=True)
        (work / "CMakeLists.txt").write_text("""
cmake_minimum_required(VERSION 3.22)
project(rollback C)
include(${PN_ROOT}/cmake/pn_host.cmake)
add_executable(roundtrip ${FIXTURE})
target_compile_options(roundtrip PRIVATE -UNDEBUG)
if(PN_CURRENT)
    target_compile_definitions(roundtrip PRIVATE PN_CURRENT=1)
endif()
target_link_libraries(roundtrip PRIVATE pn_core)
""", encoding="utf-8")
        old = build(work, "old", stock)
        new = build(work, "current", ROOT)
        state = work / "state"
        state.mkdir()
        (state / ".rollback-fixture").touch()
        for step, binary in enumerate((old, new, old, new), 1):
            print(binary.parent.name, flush=True)
            subprocess.run([binary, str(step)], cwd=state, check=True)
        # 在私有测试目录截断最新日志。/ Tear the latest slots in this disposable directory.
        for stem, offset in (("position", 12), ("reading-2a" + "00" * 31, 8)):
            slots = [state / f"{stem}.{slot}" for slot in "ab"]
            latest = max(slots, key=lambda p: int.from_bytes(p.read_bytes()[offset:offset+8], "little"))
            latest.write_bytes(latest.read_bytes()[:-1])
        for binary in (old, new):
            subprocess.run([binary, "5"], cwd=state, check=True)


if __name__ == "__main__":
    main()
