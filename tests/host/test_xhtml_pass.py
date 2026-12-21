"""原创常规/后置样式/损坏尾部与CRC语料。 / Original regular, late-style, bad-tail and CRC fixtures."""
import pathlib,struct,subprocess,sys,tempfile,zipfile
with tempfile.TemporaryDirectory() as folder:
    book=pathlib.Path(folder)/'passes.epub'
    opening='<html xmlns="http://www.w3.org/1999/xhtml">'
    head='<head><link rel="stylesheet" href="base.css"/><style>p.x {font-style:italic;text-align:center}</style></head>'
    words='中文 Word   &#x1f600; &amp; 内容 ' * 150
    body='<body><p class="x" id="start">'+words+'<b>粗体</b> 尾部</p><pre> 空格\n换行 </pre><img src="image.png" alt="替代"/></body>'
    big='<body><p class="x" id="large">'+words*35+'</p></body>'
    cases={'normal.xhtml':opening+head+body+'</html>','large.xhtml':opening+head+big+'</html>',
           'late.xhtml':opening+'<body><p class="hide">'+words+'</p><img src="http://invalid.example/a.png"/><p id="keep">'+words+'</p></body><head><style>.hide,img {display:none} p {font-weight:bold}</style></head></html>',
           'multi.xhtml':opening+head+'<head><style>p.x {text-align:left!important}</style></head>'+body+'</html>',
           'bare.xhtml':opening+body+'</html>',
           'quoted.xhtml':opening+'<body><p>“'+'长引文'*70+'<a href="#n">注</a>'+'结尾”</p><p id="n">注释</p></body></html>',
           'links.xhtml':opening+'<body><p><a href="#note">1</a></p><p id="note">note</p></body></html>',
           'compatible.xhtml':opening+head+('<body><p>'+('A & B literal <Cardinal> text '*2000)+'</p></body></html>'),
           'bad.xhtml':opening+head+big+'</wrong>',
           'crc.xhtml':opening+head+big+'</html>',
           'hidden.xhtml':opening+'<body><p class="hide" id="secret">'+words+'</p></body><head><style>.hide {display:none}</style></head></html>',
           'duplicate.xhtml':opening+head+'<body><p id="dup">'+words+'</p><p id="dup">重复</p></body></html>'}
    # 超限前的隐藏规则不能生效，超限后的坏CRC仍须拒绝。/ No partial hiding rule, no bypass of CRC after overflow.
    for css in ('_big:sheet.css','rules.css','broken.css'):
        cases[css+'.xhtml']=opening+'<head><link rel="stylesheet" href="'+css+'"/></head><body><p>A</p></body></html>'
    with zipfile.ZipFile(book,'w',compression=zipfile.ZIP_DEFLATED) as z:
        z.writestr('mimetype','application/epub+zip',compress_type=zipfile.ZIP_STORED)
        z.writestr('META-INF/container.xml','<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
        names=list(cases)+['base.css','image.png','_big:sheet.css','rules.css','broken.css']
        kinds=['application/xhtml+xml']*len(cases)+['text/css','image/png']+['text/css']*3
        z.writestr('book.opf','<package xmlns="http://www.idpf.org/2007/opf" xmlns:d="http://purl.org/dc/elements/1.1/" version="2.0" unique-identifier="u"><metadata><d:title>Original pass comparison</d:title><d:identifier id="u">original-passes</d:identifier></metadata><manifest>'+''.join(f'<item id="i{i}" href="{n}" media-type="{kinds[i]}"/>' for i,n in enumerate(names))+'</manifest><spine>'+''.join(f'<itemref idref="i{i}"/>' for i in range(len(cases)))+'</spine></package>')
        for name,text in cases.items():z.writestr(name,text)
        z.writestr('base.css','p {font-weight:bold} p.x {text-align:right} img {width:60%;max-height:80px}')
        oversized='p{display:none}'+' '*131072
        z.writestr('_big:sheet.css',oversized)
        z.writestr('rules.css','p{display:none}'*2049)
        z.writestr('broken.css',oversized,compress_type=zipfile.ZIP_STORED)
        z.writestr('image.png',b'Original identity fixture, not decoded in this test')
    # 中央与本地头一致但正文CRC错误，容器结构校验后仍须在实际EOF拒绝。/ Matching local/central headers with a wrong body CRC must still fail at actual resource EOF.
    with zipfile.ZipFile(book) as z:info=z.getinfo('crc.xhtml');start=z.start_dir
    data=bytearray(book.read_bytes());wrong=info.CRC^1;struct.pack_into('<I',data,info.header_offset+14,wrong)
    at=data.index(oversized.encode())
    data[at+len(oversized)-1]=9
    cursor=start
    while data[cursor:cursor+4]==b'PK\x01\x02':
        n,e,c=struct.unpack_from('<HHH',data,cursor+28)
        if data[cursor+46:cursor+46+n]==b'crc.xhtml':struct.pack_into('<I',data,cursor+16,wrong);break
        cursor+=46+n+e+c
    else:raise AssertionError('missing CRC fixture entry')
    book.write_bytes(data)
    subprocess.run([sys.argv[1],str(book)],check=True,timeout=120)
