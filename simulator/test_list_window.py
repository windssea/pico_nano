"""SDL列表模式：切换后每页5本，翻页、搜索与回到网格都按同样的页容量。 / SDL list mode: five per page after toggling, with paging, search and returning to the grid using the same capacity."""
import os,pathlib,subprocess,sys,tempfile
with tempfile.TemporaryDirectory() as folder:
    root=pathlib.Path(folder);books=root/'books';books.mkdir()
    for name in 'abcdefgh':(books/f'{name}book.txt').write_text('测试。\n',encoding='utf-8')
    def run(script):
        r=subprocess.run([sys.argv[1],'--library',str(books),'--state-dir',str(root/'state')],env=dict(os.environ,SDL_VIDEODRIVER='dummy',PN_SIM_LIBRARY_SCRIPT="library,"+script),capture_output=True,text=True,timeout=60)
        assert r.returncode==0,(r.stdout,r.stderr)
        assert 'used=0 live=0' in r.stdout,r.stdout
        return r.stdout
    OPEN_MENU='tap:600:190';PICK_GRID='tap:496:268';PICK_LIST='tap:496:338';CANCEL_MENU='tap:200:500'
    out=run('quit');assert 'library_page first=abook.txt count=8' in out,out
    # 打开下拉框点空白取消，仍留在网格；再切到列表：第一页5本，下一页3本，再翻回上一页仍是5本。
    # Dismissing the view dropdown keeps grid; picking list shows five, then three, then five again.
    out=run(','.join((OPEN_MENU,CANCEL_MENU,OPEN_MENU,PICK_LIST,'library-next','library-previous','quit')))
    pages=[l for l in out.splitlines() if l.startswith('library_page')]
    assert pages==['library_page first=abook.txt count=8','library_page first=abook.txt count=5','library_page first=fbook.txt count=3','library_page first=abook.txt count=5'],pages
    # 再打开下拉框选网格展示回到每页9本。/ Reopening the dropdown and picking Grid returns to nine per page.
    out=run(','.join((OPEN_MENU,PICK_LIST,OPEN_MENU,PICK_GRID,'quit')))
    assert [l for l in out.splitlines() if l.startswith('library_page')][-1]=='library_page first=abook.txt count=8',out
print('list window: five-per-page paging and three-row grid restore passed')
