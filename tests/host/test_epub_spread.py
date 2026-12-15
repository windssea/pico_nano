"""复用两章样本验证双栏续读。 / Reuse the two-section fixture for spread resumption."""
import pathlib
import subprocess
import sys
import tempfile

from test_epub_long_chapter import make_book

with tempfile.TemporaryDirectory() as folder:
    root = pathlib.Path(folder)
    book = root / "spread.epub"
    make_book(book, 64)
    subprocess.run([sys.argv[1], book, root / "state"], check=True, timeout=120)
