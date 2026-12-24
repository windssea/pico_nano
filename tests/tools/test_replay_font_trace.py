"""匿名键分类和精确打包容量。 / Anonymous key attribution and exact packing capacity."""
import unittest
from tools.replay_font_trace import events, observed, replay


def glyph(cp, delta=0, result="insert", slot=0):
    return f"PNGLYPH foreground 9 1 {cp} 44 0 1 {delta} {result} {slot} 10 10 2 98 32"


class TraceTests(unittest.TestCase):
    def test_causes(self):
        lines = [glyph(1), glyph(1, 8, slot=1), "PNEVICT 1 0 cross_face_lru",
                 glyph(1, result="not_inserted"), glyph(1), "PNDROP 1 reclaimed", glyph(1)]
        self.assertEqual(observed(lines)["counts"], dict(first=1, phase=1, cross_face_lru=1, not_inserted=1, reclaimed=1))

    def test_capacity(self):
        data = list(events([glyph(1), glyph(2), glyph(1, 1)]))
        self.assertEqual(replay(data, 200, 256, False, False)["counts"]["phase"], 1)
        self.assertEqual(replay(data, 200, 256, True, False)["counts"]["self_lru"], 1)
        self.assertEqual(replay(data, 200, 256, True, True)["counts"]["hit"], 1)
        self.assertEqual(replay(data, 1, 256, True, False, True)["counts"]["hit"], 1)
