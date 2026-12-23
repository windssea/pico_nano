"""真实重开与跨会话派生页。/ Real reopen and cross-session derived pages."""
import os, pathlib, subprocess, sys, tempfile, zipfile

exe, font, fixtures = sys.argv[1:]
image = (pathlib.Path(fixtures) / "jpeg-large-progressive.jpg").read_bytes()
with tempfile.TemporaryDirectory() as folder:
    root = pathlib.Path(folder)
    cbz, epub = root/"comic.cbz", root/"comic.epub"
    with zipfile.ZipFile(cbz,"w") as z:
        for i in (3,1,2):
            z.writestr(f"{i}.jpg", image)
    with zipfile.ZipFile(epub,"w") as z:
        z.writestr("mimetype","application/epub+zip")
        z.writestr("META-INF/container.xml",'<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
        items = "".join(f'<item id="p{i}" href="{i}.xhtml" media-type="application/xhtml+xml"/>' for i in range(3))
        spine = "".join(f'<itemref idref="p{i}"/>' for i in range(3))
        z.writestr("book.opf",f'<package xmlns="http://www.idpf.org/2007/opf" xmlns:d="http://purl.org/dc/elements/1.1/" version="2.0" unique-identifier="u"><metadata><d:identifier id="u">comic</d:identifier><d:title>Comic</d:title></metadata><manifest>{items}<item id="i" href="i.jpg" media-type="image/jpeg"/></manifest><spine>{spine}</spine></package>')
        for i in range(3):
            z.writestr(f"{i}.xhtml",'<html xmlns="http://www.w3.org/1999/xhtml"><body><img src="i.jpg"/></body></html>')
        z.writestr("i.jpg",image)
    def run(book, mode, budget=5891448):
        name = str(mode) + book.suffix if 3<=mode<=6 else str(budget)
        state = root / ("state"+name)
        state.mkdir(exist_ok=True)
        return subprocess.check_output([exe,book,font,state,str(mode),str(budget)],
            env=dict(os.environ,PN_READING_CACHE=str(root/("tf"+name))))
    for budget in (3<<20,4<<20):
        expected=run(cbz,0,budget)
        assert run(cbz,1,budget)==expected
        path=next((root/("tf"+str(budget))).rglob("*.pgy"))
        data=bytearray(path.read_bytes())
        assert data[:8]==b"PNGRAY4B"
        for invalid in (data[:-1],data+b"x",b"UNKNOWN!"+data[8:],data[:40]+bytes(4)+data[44:]):
            path.write_bytes(invalid)
            assert run(cbz,7,budget)==expected
        data[68]^=31
        path.write_bytes(data)
        assert run(cbz,2,budget)==expected
    for mode in (5,6):run(cbz,mode)
    for book in (cbz,epub):
        for mode in (3,4):
            run(book,mode)
