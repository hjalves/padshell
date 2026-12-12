#!/usr/bin/env python3
"""Makes romfs/fonts/NotoSymbols-padshell*.ttf: the symbol glyphs padshell's
other fonts lack (e.g. U+23F5 ⏵, Braille spinners, U+23BF ⎿, U+29C9 ⧉), cut
from Noto Sans Symbols 2, Noto Sans Symbols and Noto Sans Math. Each keeps
only what the fonts before it in the fallback chain (DejaVu Sans Mono, Noto
Emoji, then the previous subsets) don't have, in the symbol blocks.

    uv run --with fonttools tools/subset-symbol-fonts.py [noto font dir]

The dir defaults to /usr/share/fonts/noto (Arch: noto-fonts).
"""
import os
import sys

from fontTools import subset
from fontTools.ttLib import TTFont

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = os.path.join(HERE, "..", "romfs", "fonts")
SRC = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/noto"

# Symbol blocks only: no letters, digits or punctuation that would show in a
# different style from the main font.
BLOCKS = [
    (0x2190, 0x21FF),    # Arrows
    (0x2200, 0x22FF),    # Mathematical Operators
    (0x2300, 0x23FF),    # Miscellaneous Technical
    (0x2400, 0x243F),    # Control Pictures
    (0x2460, 0x24FF),    # Enclosed Alphanumerics
    (0x2500, 0x25FF),    # Box Drawing, Block Elements, Geometric Shapes
    (0x2600, 0x27BF),    # Miscellaneous Symbols, Dingbats
    (0x27C0, 0x27FF),    # Misc Mathematical Symbols-A, Supplemental Arrows-A
    (0x2800, 0x28FF),    # Braille Patterns
    (0x2900, 0x2AFF),    # Supplemental Arrows-B, Misc Mathematical Symbols-B, Supplemental Operators
    (0x2B00, 0x2BFF),    # Miscellaneous Symbols and Arrows
    (0x1F650, 0x1F67F),  # Ornamental Dingbats
    (0x1F780, 0x1F8FF),  # Geometric Shapes Extended, Supplemental Arrows-C
    (0x1FB00, 0x1FBFF),  # Symbols for Legacy Computing
]

def in_blocks(cp):
    return any(a <= cp <= b for a, b in BLOCKS)

covered = set()
for name in ("DejaVuSansMono.ttf", "NotoEmoji.ttf"):
    covered |= set(TTFont(os.path.join(FONTS, name)).getBestCmap())

for src, out in (("NotoSansSymbols2-Regular.ttf", "NotoSymbols-padshell.ttf"),
                 ("NotoSansSymbols-Regular.ttf", "NotoSymbols-padshell2.ttf"),
                 ("NotoSansMath-Regular.ttf", "NotoSymbols-padshell3.ttf")):
    path = os.path.join(SRC, src)
    cps = sorted(cp for cp in TTFont(path).getBestCmap() if in_blocks(cp) and cp not in covered)
    opts = subset.Options()
    opts.layout_features = []      # no shaping: padshell draws one glyph at a time
    opts.name_IDs = ["*"]
    opts.notdef_outline = True
    opts.hinting = False
    font = subset.load_font(path, opts)
    sub = subset.Subsetter(opts)
    sub.populate(unicodes=cps)
    sub.subset(font)
    dst = os.path.join(FONTS, out)
    subset.save_font(font, dst, opts)
    covered |= set(cps)
    print(f"{out}: {len(cps)} glyphs from {src}, {os.path.getsize(dst) // 1024} KB")
