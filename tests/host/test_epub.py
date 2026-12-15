"""构造EPUB验证同源出版物结构及拒绝路径。 / Construct EPUBs to verify shared publication structure and rejection paths."""
import json
import hashlib
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import zipfile
import struct

binary = sys.argv[1]
container = '<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container" version="1.0"><rootfiles><rootfile full-path="OPS/book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>'
package = '''<o:package xmlns:o="http://www.idpf.org/2007/opf" xmlns:d="http://purl.org/dc/elements/1.1/" version="2.0" unique-identifier="uid">
<o:metadata><d:title>测试 &amp; Book</d:title><d:creator>作者</d:creator><d:identifier id="uid">urn:test:1</d:identifier><d:language>zh</d:language><o:meta name="cover" content="cover"/></o:metadata>
<o:manifest><o:item id="two" href="Text/b.xhtml" media-type="application/xhtml+xml"/><o:item id="one" href="Text/a.xhtml" media-type="application/xhtml+xml"/><o:item id="cover" href="Images/cover.jpg" media-type="image/jpeg"/><o:item id="toc" href="toc.ncx" media-type="application/x-dtbncx+xml"/></o:manifest>
<o:spine toc="toc"><o:itemref idref="one"/><o:itemref idref="two" linear="no"/></o:spine></o:package>'''
with tempfile.TemporaryDirectory() as folder:
    path = pathlib.Path(folder) / "book.epub"
    def write(opf=package, con=container, mimetype=b"application/epub+zip", extra=None, stored_opf=False, mime_method=zipfile.ZIP_STORED):
        with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as book:
            book.writestr("mimetype", mimetype, compress_type=mime_method)
            book.writestr("META-INF/container.xml", con)
            book.writestr("OPS/book.opf", opf, compress_type=zipfile.ZIP_STORED if stored_opf else zipfile.ZIP_DEFLATED)
            for name in ["Text/a.xhtml", "Text/b.xhtml", "Images/cover.jpg", "toc.ncx"]:
                book.writestr("OPS/" + name, b"resource")
            if extra:
                for name, content in extra.items():
                    book.writestr(name, content)
    def run(success=True, env=None):
        result = subprocess.run([binary, str(path)], capture_output=True, timeout=30, env=dict(os.environ, **(env or {})))
        if success is not None:
            assert (result.returncode == 0) == success, result.stderr
        assert b"used=0 live=0" in result.stderr, result.stderr
        if result.returncode != 0 and env and "PN_EPUB_FAIL_AT" in env:
            assert not result.stdout, "Failed publication must not publish partial JSON"
        return result
    write()
    result = run()
    data = json.loads(result.stdout)
    assert data["title"] == "测试 & Book" and data["creator"] == "作者"
    assert data["spine_count"] == 2 and data["manifest_count"] == 4
    assert [x["id"] for x in data["spine"]] == ["one", "two"]
    assert [x["linear"] for x in data["spine"]] == [True, False]
    assert data["cover_declared"] and data["cover_path"] == "OPS/Images/cover.jpg"
    attempts = int(re.search(rb"attempts=(\d+)", result.stderr)[1])
    for fault in range(1, attempts + 1):
        failed = run(None, {"PN_EPUB_FAIL_AT": str(fault)})
        # 可选暂存失败不能改变已验证出版物输出。/ Failed optional storage must not change verified publication output.
        if failed.returncode == 0:
            assert failed.stdout == result.stdout
    run(False, {"PN_EPUB_DETACH": "1"})
    write(opf=package.encode("utf-16"), con=container.encode("utf-16"));run()
    write(opf="<!DOCTYPE o:package SYSTEM 'http://example.invalid/opf.dtd'>" + package);run()
    epub3 = package.replace('version="2.0"', 'version="3.0"').replace('id="one" href=', 'id="one" properties="nav" href=').replace('<o:meta name="cover" content="cover"/>', '<o:meta property="rendition:layout">pre-paginated</o:meta>').replace('id="cover" href=', 'id="cover" properties="cover-image" href=')
    write(opf=epub3);data=json.loads(run().stdout)
    assert data["version"]==3 and data["nav_path"]=="OPS/Text/a.xhtml" and data["fixed_layout"] and data["cover_declared"]
    # 仅允许清单中的字体混淆；正文或未知算法仍拒绝。/ Only manifest font obfuscation is allowed; reject protected prose and unknown algorithms.
    font_opf = epub3.replace('</o:manifest>', '<o:item id="letter" href="Assets/letter.ttf" media-type="font/ttf"/></o:manifest>')
    enc = ('<encryption xmlns="urn:oasis:names:tc:opendocument:xmlns:container" xmlns:e="http://www.w3.org/2001/04/xmlenc#">'
           '<e:EncryptedData><e:EncryptionMethod Algorithm="http://www.idpf.org/2008/embedding"/><e:CipherData>'
           '<e:CipherReference URI="OPS/Assets/letter.ttf"/></e:CipherData></e:EncryptedData></encryption>')
    def protected(description, success):
        write(opf=font_opf, extra={"OPS/Assets/letter.ttf": b"fixture", "META-INF/encryption.xml": description})
        run(success)
    protected(enc, True)
    mime = b'application/epub+zip'
    typo = package.replace('xmlns:o=', 'mlns=').replace('<o:', '<').replace('</o:', '</')
    empty = package.replace('urn:test:1', '   ')
    combined = typo.replace('id="uid"', 'id="other"')
    def verify(opf, suffix=b'', ok=True, fallback=False, extra=None, error=None, mime_method=zipfile.ZIP_STORED):
        write(opf=opf,mimetype=mime+suffix,extra=extra,mime_method=mime_method)
        result=run(ok)
        if ok:
            expected='sha256:'+hashlib.sha256(path.read_bytes()).hexdigest() if fallback else 'urn:test:1'
            assert json.loads(result.stdout)['identifier']==expected
        if error is not None:
            assert f'epub status={error} '.encode() in result.stderr,result.stderr
        if len(sys.argv)>2:
            job=subprocess.run([sys.argv[2],str(path)],capture_output=True,check=True,timeout=20)
            assert (b'publication status=0 ' in job.stdout)==ok,job.stdout
            if error is not None: assert f'publication status={error} '.encode() in job.stdout
            with tempfile.TemporaryDirectory() as root:
                upload=subprocess.run([sys.argv[3],root,str(path),'1','trial.epub'],capture_output=True,timeout=20)
                if error is not None: assert f'status={error} '.encode() in upload.stdout
                target=pathlib.Path(root)/'piconano/books/trial.epub'
                assert (upload.returncode==0)==ok and target.exists()==ok,upload.stdout
                if ok: assert target.read_bytes()==path.read_bytes()
    verify(package)
    verify(package,b'\r\n')
    verify(package,mime_method=zipfile.ZIP_DEFLATED)
    verify(typo)
    verify(combined,b'\r\n',fallback=True,mime_method=zipfile.ZIP_DEFLATED)
    first=json.loads(run().stdout)['identifier']
    other=path.with_name('renamed.epub')
    other.write_bytes(path.read_bytes())
    assert json.loads(subprocess.check_output([binary,str(other)],stderr=subprocess.PIPE))['identifier']==first
    verify(combined,b'\r\n',fallback=True,extra={'OPS/Text/extra.xhtml':b'<p>Another edition</p>'},mime_method=zipfile.ZIP_DEFLATED)
    assert json.loads(run().stdout)['identifier']!=first
    for opf in (empty, package.replace(' unique-identifier="uid"',''), package.replace('unique-identifier="uid"','unique-identifier=""'),
                package.replace('id="uid"','id="other"'),package.replace('<d:identifier id="uid">urn:test:1</d:identifier>','')):
        verify(opf,fallback=True)
    verify(combined,b'\r\n',fallback=True)
    verify(combined,b'\r\n',fallback=True,extra={'OPS/changed':b'2'})
    verify(package.replace('</o:manifest>','<o:item id="style" href="absent.css" media-type="text/css"/></o:manifest>'))
    verify(package.replace('Text/a.xhtml','missing.xhtml'),ok=False,error=12)
    verify(font_opf.replace('urn:test:1',''),ok=False,error=9,extra={'OPS/Assets/letter.ttf':b'fixture','META-INF/encryption.xml':enc})
    for suffix in (b'\r',b'\n',b'  ',b'\r\n\r\n',b'\0\0'):verify(package,suffix,False)
    for bad in (typo.replace('mlns=', 'miss='),typo.replace('http://www.idpf.org/2007/opf','urn:wrong'),
                typo.replace('mlns=', 'xmlns="" mlns='),typo.replace('mlns=', 'xmlns="urn:bad" mlns='),
                typo.replace('<manifest>', '<manifest xmlns="">')):
        verify(bad,ok=False)
    write(mimetype=mime+b'\r\n')
    # 内容和两份头保持一致，仅CRC错误。/ Valid payload and matching headers, with only the CRC wrong.
    bad_crc=bytearray(path.read_bytes())
    bad_crc[14]^=1
    bad_crc[bad_crc.index(b'PK\x01\x02')+16]^=1
    path.write_bytes(bad_crc)
    assert b'epub status=10 ' in run(False).stderr
    protected(enc.replace("OPS/Assets/letter.ttf", "OPS/Text/a.xhtml"), False)
    protected(enc.replace("OPS/Assets/letter.ttf", "OPS/Assets/unknown.ttf"), False)
    protected(enc.replace("http://www.idpf.org/2008/embedding", "urn:example:other"), False)
    protected(enc.replace("</encryption>", "<e:EncryptedData/></encryption>"), False)
    per_item = package.replace('idref="two" linear="no"', 'idref="two" linear="no" properties="rendition:layout-pre-paginated"')
    write(opf=per_item);assert json.loads(run().stdout)["fixed_layout"]
    items = ''.join(f'<o:item id="c{i}" href="Text/c{i}.xhtml" media-type="application/xhtml+xml"/>' for i in range(1000))
    refs = ''.join(f'<o:itemref idref="c{i}"/>' for i in reversed(range(1000)))
    large = re.sub(r'<o:manifest>.*?</o:manifest>', '<o:manifest>'+items+'</o:manifest>', package, flags=re.S)
    large = re.sub(r'<o:spine.*?</o:spine>', '<o:spine>'+refs+'</o:spine>', large, flags=re.S)
    large = large.replace('<o:meta name="cover" content="cover"/>', '')
    write(opf=large, extra={f'OPS/Text/c{i}.xhtml':b'resource' for i in range(1000)})
    data=json.loads(run().stdout)
    assert data["spine_count"]==1000 and [x["id"] for x in data["spine"]]==[f'c{i}' for i in reversed(range(1000))]
    write(stored_opf=True)
    with zipfile.ZipFile(path) as book:
        info = book.getinfo("OPS/book.opf")
    raw = bytearray(path.read_bytes())
    names, extras = struct.unpack_from("<HH", raw, info.header_offset + 26)
    begin = info.header_offset + 30 + names + extras
    at = raw.index(b"urn:test:1", begin)
    raw[at + 9] = ord("2")
    path.write_bytes(raw);result=run(False)
    assert not result.stdout, "A CRC failure must not publish provisional metadata"
    for invalid in [package.replace('idref="one"', 'idref="absent"'),
                    package.replace('id="two"', 'id="one"'),
                    package.replace('Text/a.xhtml', '../../escape.xhtml'),
                    package.replace('Text/a.xhtml', 'https://example.invalid/book'),
                    package.replace('application/xhtml+xml', 'application/pdf'),
                    package.replace('http://www.idpf.org/2007/opf', 'urn:wrong'),
                    package.replace('version="2.0"', 'version="9.0"'),
                    "<!DOCTYPE o:package [<!ENTITY custom 'bad'>]>" + package]:
        write(opf=invalid);run(False)
    write(mimetype=b"application/zip");run(False)
    write(extra={"META-INF/encryption.xml": b"encrypted"});run(False)
    write(opf=package.replace('version="2.0"', 'version="2.0" xml:base="elsewhere/"'));run(False)
    print("epub: metadata, namespaces, UTF16, spine identities and all allocation faults passed")
