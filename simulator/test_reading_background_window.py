"""TXT/EPUB阅读背景的草稿、确认、重开与翻页。 / TXT/EPUB paper drafts, confirmed saves, reopen and turns."""
import os,pathlib,struct,subprocess,sys,tempfile,zipfile,zlib
with tempfile.TemporaryDirectory() as folder:
 root=pathlib.Path(folder)
 for kind in ('txt','epub'):
  books=root/kind;books.mkdir();state=root/(kind+'-state')
  text='Reading paper keeps the original glyph shapes, layout and anchors. '*200
  if kind=='txt':(books/'book.txt').write_text(text,encoding='utf-8')
  else:
   with zipfile.ZipFile(books/'book.epub','w',compression=zipfile.ZIP_DEFLATED) as z:
    z.writestr('mimetype','application/epub+zip',compress_type=zipfile.ZIP_STORED)
    z.writestr('META-INF/container.xml','<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
    z.writestr('book.opf','<package xmlns="http://www.idpf.org/2007/opf" xmlns:d="http://purl.org/dc/elements/1.1/" version="3.0" unique-identifier="u"><metadata><d:title>Paper test</d:title><d:identifier id="u">paper-test</d:identifier></metadata><manifest><item id="a" href="a.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="a"/></spine></package>')
    z.writestr('a.xhtml','<html xmlns="http://www.w3.org/1999/xhtml"><body><p>'+text+'</p></body></html>')
  def run(name,script):
   frames=root/(kind+'-'+name);frames.mkdir()
   result=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(state)],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_CLOCK='12:34',PN_SIM_LIBRARY_SCRIPT='library,enter,'+script+'window-close',PN_SIM_FRAME_DIR=str(frames)),capture_output=True,text=True,timeout=120)
   assert result.returncode==0 and 'used=0 live=0' in result.stdout,(result.stdout,result.stderr)
   captures=sorted(frames.glob('frame-*.pgm'));assert 'library_return status=0' in result.stdout,result.stdout
   return captures[-2].read_bytes().split(b'255\n',1)[1],result.stdout
  def body(p):return p[32*684:1144*684]
  plain,_=run('plain','')
  cancelled,out=run('cancel','styles,tap:500:420,tap:500:560,tap:312:220,style-preview,style-form,style-cancel,')
  assert 'style_ui command=68 status=0' in out and body(cancelled)==body(plain) and not list(state.glob('*.style.*')),out
  paper,out=run('apply','styles,tap:500:420,tap:500:560,tap:312:220,style-apply,')
  assert body(paper)!=body(plain) and all(b==0 for a,b in zip(body(plain),body(paper)) if a==0),out
  payload=max((p.read_bytes() for p in state.glob('*.style.*')),key=lambda b:int.from_bytes(b[8:16],'little'));at=payload.index(b'PNTS')
  assert struct.unpack_from('<HH',payload,at+4)==(7,4)
  reopened,_=run('reopen','');assert body(reopened)==body(paper)
  flipped,_=run('turn','next,wait:300,previous,');assert body(flipped)==body(paper)
  none,_=run('none','styles,tap:500:420,tap:500:560,tap:100:220,style-apply,');assert body(none)==body(plain)
  texture,out=run('texture','styles,tap:500:420,tap:500:560,tap:524:220,style-apply,')
  payload=max((p.read_bytes() for p in state.glob('*.style.*')),key=lambda b:int.from_bytes(b[8:16],'little'));at=payload.index(b'PNTS')
  assert struct.unpack_from('<HH',payload,at+4)==(7,7) and body(texture)!=body(plain)
  path=max(state.glob('*.style.*'),key=lambda p:int.from_bytes(p.read_bytes()[8:16],'little'))
  template=bytearray(path.read_bytes());at=template.index(b'PNTS')
  for offset,value in ((40,48),(42,160),(44,35),(46,1),(48,40),(52,10),(54,2),(56,2),(58,2),(60,2),(62,3)):struct.pack_into('<H',template,at+offset,value)
  def legacy_record(identifier):
   data=bytearray(template);struct.pack_into('<HH',data,at+4,7 if identifier else 6,identifier);struct.pack_into('<I',data,len(data)-4,zlib.crc32(data[:-4])&0xffffffff);path.write_bytes(data)
   return {p:p.read_bytes() for p in state.glob('*.style.*')}
  before=legacy_record(0);styled_plain,_=run('styled-none','');assert all(p.read_bytes()==v for p,v in before.items()) and body(styled_plain)!=body(plain)
  for identifier in range(1,9):
   before=legacy_record(identifier);restored,_=run('legacy-'+str(identifier),'');assert all(p.read_bytes()==v for p,v in before.items())
   if identifier not in (4,7):assert body(restored)==body(styled_plain),(kind,identifier)
  run('final-none','styles,tap:500:420,tap:500:560,tap:100:220,style-apply,')
  # 去上下栏、四向正文边距与阅读背景四向边距：从背景页进入“边距与栏位”调大背景四向边距并隐藏上下栏，验证白边、重开保持及复位。
  # Bar-less mode, 4-side body margins and 4-side background margins: open from background gallery, verify outer white border, persistence and reset.
  margined,out=run('bg-margins','styles,tap:500:420,tap:500:560,tap:312:220,tap:500:560,tap:340:1140,tap:300:440,tap:280:550,tap:280:550,tap:280:820,tap:280:820,tap:600:820,tap:600:820,tap:280:930,tap:280:930,tap:600:930,tap:600:930,tap:500:1150,')
  assert 'style_ui command=2 status=0 active=0' in out,out
  assert all(b==255 for b in margined[:4*684]) and all(b==255 for b in margined[1212*684:]) and all(margined[y*684]==255 and margined[y*684+683]==255 for y in range(1216)),kind
  assert run('bg-margins-reopen','')[0]==margined,kind
  # 400 px 的上下正文和背景留白，保存后从书库重开核对整帧。/ Reopen 400 px text and paper margins and compare the entire reading frame.
  margin_page='styles,tap:500:775,tap:590:1030,'
  run('text-top-400',margin_page+'tap:280:550,'*20+'tap:500:1150,')
  run('text-bottom-400',margin_page+'tap:600:550,'*20+'tap:500:1150,')
  run('bg-top-400',margin_page+'tap:280:820,'*20+'tap:500:1150,')
  tall,_=run('bg-margins-400',margin_page+'tap:600:820,'*20+'tap:500:1150,')
  assert tall[:400*684]==bytes([255])*(400*684) and tall[816*684:]==bytes([255])*(400*684),kind
  assert min(tall[400*684:816*684])<128 and run('bg-margins-400-reopen','')[0]==tall,kind
  run('bg-margins-reset','styles,tap:500:775,tap:600:90,tap:500:1150,')
  ink_mask,_=run('crop-ink-mask','styles,tap:500:420,tap:500:560,tap:100:220,style-apply,')
  zero,_=run('zero','styles,tap:500:420,tap:500:560,tap:312:220,style-apply,')
  crop_script='styles,tap:500:775,tap:590:1030,tap:68:820,tap:400:820,tap:68:930,tap:400:930,'
  cancelled,out=run('crop-cancel',crop_script+'tap:170:1150,tap:340:1140,tap:70:90,style-cancel,')
  assert cancelled==zero,(kind,out)
  negative,out=run('crop-apply',crop_script+'tap:500:1150,')
  assert 'style_ui command=2 status=0 active=0' in out and negative!=zero,kind
  assert all(b==0 for a,b in zip(body(ink_mask),body(negative)) if a==0),kind
  assert run('crop-warm','lock,lock,wait:200,')[0]==negative,kind
  assert run('crop-turn','next,wait:300,previous,')[0]==negative,kind
  print(kind,'paper: IDs 4/7, preview/apply/reopen/turns, bar-less & 4-side body/bg margins; all eight legacy IDs preserve nondefault typesetting and original journal bytes')
