"""内置字体片段生成器的确定性、完整还原与坏来源拒绝。 / Font-view generation determinism, full reconstruction and invalid-source rejection."""
import contextlib
import importlib.util
import io
import pathlib
import struct
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('font_view', ROOT/'tools/embed_font_view.py')
view = importlib.util.module_from_spec(spec)
spec.loader.exec_module(view)


class FontView(unittest.TestCase):
    def setUp(self):
        self.source = ROOT/'assets/fonts/read-pico-ui.ttf'
        self.base = ROOT/'assets/fonts/read-pico-reading.ttf'

    def test_exact_and_deterministic(self):
        data, base = self.source.read_bytes(), self.base.read_bytes()
        local, spans = view.share(data, base)
        restored, begin = bytearray(), 0
        for end, offset in spans:
            bank = base if offset >> 31 else local
            start = offset & 0x7fffffff
            restored.extend(bank[start:start+end-begin]); begin = end
        self.assertEqual(bytes(restored), data)
        self.assertGreater(len(data)-len(local)-8*len(spans), 200*1024)
        self.assertEqual((local, spans), view.share(data, base))
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()):
            a, b = pathlib.Path(tmp)/'a.c', pathlib.Path(tmp)/'b.c'
            view.generate(self.source, self.base, a)
            view.generate(self.source, self.base, b)
            self.assertEqual(a.read_bytes(), b.read_bytes())

    def test_mask_preview_ui_coverage(self):
        # 模拟器可回退到完整字库，直接检查设备 UI 字库的 BMP 映射。
        # SDL may fall back to a full face. Check the device UI font's BMP mapping directly.
        data = self.source.read_bytes()
        def u16(at):
            return struct.unpack_from('>H', data, at)[0]
        def u32(at):
            return struct.unpack_from('>I', data, at)[0]
        cmap = next(u32(i+8) for i in range(12, 12+16*u16(4), 16) if data[i:i+4] == b'cmap')
        table = next(cmap+u32(i+4) for i in range(cmap+4, cmap+4+8*u16(cmap+2), 8)
                     if u16(i) == 3 and u16(i+2) == 1)
        self.assertEqual(u16(table), 4)
        stride = u16(table+6)
        def glyph(cp):
            end = next(i for i in range(table+14, table+14+stride, 2) if u16(i) >= cp)
            start = u16(end+stride+2)
            if cp < start:
                return 0
            delta, offset = u16(end+2*stride+2), end+3*stride+2
            index = u16(offset+u16(offset)+2*(cp-start)) if u16(offset) else cp
            return (index+delta) & 0xffff if index else 0
        ui = (ROOT/'components/pn_personalization/pn_wallpaper_ui.c').read_text(encoding='utf8')
        lines = ui.split('static const char *const lines[]={', 1)[1].split('};', 1)[0]
        chars = {ord(c) for c in lines if ord(c) > 127}
        self.assertGreater(len(chars), 20)
        self.assertEqual([chr(cp) for cp in sorted(chars) if not glyph(cp)], [])

    def test_invalid_inputs(self):
        original = self.source.read_bytes()
        for size in (0, 8, 12, 100, len(original)-1):
            with self.assertRaises(ValueError):
                view.glyphs(original[:size])
        broken = bytearray(original); struct.pack_into('>I', broken, 20, len(original)+1)
        with self.assertRaises(ValueError):
            view.glyphs(broken)
        broken = bytearray(original); broken[28:32] = broken[12:16]
        with self.assertRaises(ValueError):
            view.glyphs(broken)
        with self.assertRaises(ValueError):
            view.share(b'not a font', self.base.read_bytes())


if __name__ == '__main__':
    unittest.main()
