"""逐块验证书架像素，保留触控所用的列顶表。 / Verify shelf pixels per block and keep hit-test column heads directly addressable."""
import pathlib
import sys

from embed_binary import emit_deflate_blocks, emit_raw

source, output = map(pathlib.Path, sys.argv[1:])
data = source.read_bytes()
pixels = (778 + 3 * 62) * 342
if len(data) != pixels + 3 * 684:
    raise ValueError("Unexpected bookshelf art dimensions")
output.write_text(emit_deflate_blocks(data[:pixels], "pn_shelf_art", 32768)
                  + emit_raw(data[pixels:], "pn_shelf_heads"), encoding="utf8")
