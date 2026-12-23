"""原创彩线 65×49，Pillow 13 quality 80，灰、原生 RGB、三种 YCbCr。 / Original 65×49 color lines, Pillow 13 quality 80, gray, RGB and three YCbCr samplings."""
import pathlib, subprocess, sys, tempfile, zipfile

fixtures = pathlib.Path(sys.argv[2])
with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(fixtures / "comic-jpeg.zip") as archive:
    files = []
    for name in archive.namelist():
        path = pathlib.Path(tmp) / name
        path.write_bytes(archive.read(name))
        files.append(path)
    subprocess.run([sys.argv[1], *files, fixtures / "jpeg-large-progressive.jpg"], check=True)
