# Zone Chat Pixel, the room chat's font (packaging/wasm/index.html, Antonio,
# 2026-11-28: "mimic the rendering style" of the Zone's chat, 1997-2004).
#   python3 build.py   (freetype-py and fonttools with brotli), then put the
#   two .woff2 files in index.html's @font-face rules as base64.
#   python3 build.py room   the room window's Classic fonts, into ../../rooms/
#   (then their names in index.html's Classic @font-face rules).
#   python3 build.py chat   the chat's other sizes (players' text styles), the
#   same way.
# The Zone's chat, measured from a 2004 screenshot: names in Arial 13 px and
# what was said in Verdana Bold 13 px, both drawn 1-bit (no smoothing) with
# their TrueType hinting. Each glyph here is that kind of bitmap, from a free
# look-alike, made into a font of square pixels.
# smoothing), TrueType-hinted bitmap of a free font at the size the Zone used,
# drawn as whole squares, so the browser shows hard pixel edges everywhere.
#   Regular (names): Liberation Sans 2.1.5 at 13 px (metrics match Arial 13 px).
#   Bold (what was said): DejaVu Sans Bold at 12 px (matches Verdana Bold 13 px).
# Designed for font-size 13px: one font pixel = 1 CSS px. Ascent 12 + descent 4
# = 16 px, so a 16 px line puts the baseline on a whole pixel.
import os, sys, ctypes, freetype
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
freetype.raw.FT_Property_Set(freetype.get_handle(), b'truetype', b'interpreter-version', ctypes.byref(ctypes.c_uint(35)))
U = 100            # font units per pixel
UPM = 13 * U       # 13 px to the em
ASC, DESC = 12 * U, 4 * U
CHARS = [c for c in range(0x20, 0x7f)] + [c for c in range(0xa0, 0x180)] + \
        [0x2018, 0x2019, 0x201c, 0x201d, 0x2013, 0x2014, 0x2026, 0x2022, 0x20ac, 0x2122, 0x2039, 0x203a]

def build(src, px, family, style, weight, out, notice, size=13, asc=12, desc=4):
    U = 100; UPM = size * U; ASC, DESC = asc * U, desc * U
    face = freetype.Face(src)
    face.set_pixel_sizes(0, px)
    names, cmap, glyphs, metrics = ['.notdef'], {}, {}, {}
    pen = TTGlyphPen(None)
    glyphs['.notdef'] = pen.glyph(); metrics['.notdef'] = (round(size * 0.6) * U, 0)
    for cp in CHARS:
        if face.get_char_index(cp) == 0:
            continue
        face.load_char(chr(cp), freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_MONO)
        g = face.glyph; bm = g.bitmap
        rows = []
        for r in range(bm.rows):
            runs, c = [], 0
            while c < bm.width:
                if bm.buffer[r * bm.pitch + (c >> 3)] & (0x80 >> (c & 7)):
                    s = c
                    while c < bm.width and bm.buffer[r * bm.pitch + (c >> 3)] & (0x80 >> (c & 7)):
                        c += 1
                    runs.append((s, c))
                else:
                    c += 1
            rows.append(runs)
        # Runs that repeat on the rows below become one taller rectangle.
        rects, open_ = [], {}
        for r, runs in enumerate(rows + [[]]):
            now = set(runs)
            for run in list(open_):
                if run not in now:
                    rects.append((run, open_.pop(run), r))
            for run in runs:
                if run not in open_:
                    open_[run] = r
        pen = TTGlyphPen(None)
        for (c0, c1), r0, r1 in rects:
            x0, x1 = (g.bitmap_left + c0) * U, (g.bitmap_left + c1) * U
            y1, y0 = (g.bitmap_top - r0) * U, (g.bitmap_top - r1) * U
            pen.moveTo((x0, y0)); pen.lineTo((x0, y1)); pen.lineTo((x1, y1)); pen.lineTo((x1, y0)); pen.closePath()
        name = 'uni%04X' % cp
        names.append(name); cmap[cp] = name; glyphs[name] = pen.glyph()
        metrics[name] = ((g.advance.x >> 6) * U, min([(g.bitmap_left + c0) * U for (c0, c1), a, b in rects], default=0))
    fb = FontBuilder(UPM, isTTF=True)
    fb.setupGlyphOrder(names)
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=ASC, descent=-DESC, lineGap=0)
    fb.setupNameTable({'familyName': family, 'styleName': style, 'uniqueFontIdentifier': family + ' ' + style,
                       'fullName': family + ' ' + style, 'psName': family.replace(' ', '') + '-' + style,
                       'version': 'Version 1.000', 'copyright': notice,
                       'licenseDescription': notice})
    fb.setupOS2(sTypoAscender=ASC, sTypoDescender=-DESC, sTypoLineGap=0, usWinAscent=ASC, usWinDescent=DESC,
                version=4, usWeightClass=weight, fsSelection=(0x20 if weight >= 700 else 0x40) | 0x80, achVendID='NONE')
    fb.setupPost()
    from fontTools.misc.timeTools import timestampFromString
    t = timestampFromString('Sat Nov 28 00:00:00 2026')
    fb.setupHead(unitsPerEm=UPM, created=t, modified=t)
    fb.font['head'].macStyle = 1 if weight >= 700 else 0
    fb.save(out + '.ttf')
    fb.font.flavor = 'woff2'
    fb.save(out + '.woff2')
    print(out, len(names), 'glyphs')

# The room window's text in Classic (the whole room as 1997 drew it): Verdana
# at each size the room uses, from DejaVu Sans at the size whose hinted widths
# and heights come closest (measured against Verdana's hinted bitmaps), and
# Tahoma 12 px (the toolbar, the status line) from Liberation Sans 12 px.
# Line metrics are Verdana's (ascent 2059, descent 430 of 2048) rounded, so a
# line is as tall as Verdana's.
D = '/usr/share/fonts/truetype/dejavu/'
L = '/usr/share/fonts/truetype/liberation/'
DV = ('Pixel rendering of DejaVu Sans 2.37: Copyright (c) 2003 by Bitstream, Inc. All Rights Reserved. Copyright (c) 2006 by Tavmjong Bah. '
      'DejaVu changes are in public domain. Bitstream Vera Fonts license (LICENSE-Bitstream-Vera.txt). Not Bitstream Vera, Arev or DejaVu.')
LS = ('Pixel rendering of Liberation Sans 2.1.5: Digitized data copyright (c) 2010 Google Corporation. Copyright (c) 2012 Red Hat, Inc. '
      'Licensed under the SIL Open Font License, Version 1.1 (OFL.txt). Not Liberation Sans.')
ROOM = [  # (family, css px, weight, source, raster px)
    ('Zone Room Pixel 9', 9, 700, D + 'DejaVuSans-Bold.ttf', 9),
    ('Zone Room Pixel 10', 10, 400, D + 'DejaVuSans.ttf', 10),
    ('Zone Room Pixel 10', 10, 700, D + 'DejaVuSans-Bold.ttf', 10),
    ('Zone Room Pixel 11', 11, 400, D + 'DejaVuSans.ttf', 11),
    ('Zone Room Pixel 11', 11, 700, D + 'DejaVuSans-Bold.ttf', 11),
    ('Zone Room Pixel 12', 12, 400, D + 'DejaVuSans.ttf', 12),
    ('Zone Room Pixel 12', 12, 700, D + 'DejaVuSans-Bold.ttf', 11),
    ('Zone Room Pixel 13', 13, 400, D + 'DejaVuSans.ttf', 13),
    ('Zone Room Pixel 13', 13, 700, D + 'DejaVuSans-Bold.ttf', 12),
    ('Zone Room Pixel 14', 14, 400, D + 'DejaVuSans.ttf', 14),
    ('Zone Room Pixel 14', 14, 700, D + 'DejaVuSans-Bold.ttf', 14),
    ('Zone Room Pixel 15', 15, 700, D + 'DejaVuSans-Bold.ttf', 15),
    ('Zone Room Pixel Tahoma 12', 12, 400, L + 'LiberationSans-Regular.ttf', 12),
]
def room():
    for fam, size, w, src, px in ROOM:
        asc, desc = round(size * 2059 / 2048), round(size * 430 / 2048)
        out = 'zone-room-pixel-' + fam.split('Pixel ')[1].lower().replace(' ', '') + '-' + str(w)
        build(src, px, fam, 'Bold' if w >= 700 else 'Regular', w, out, LS if 'Liberation' in src else DV.replace('DejaVu Sans 2.37', 'DejaVu Sans Bold 2.37' if 'Bold' in src else 'DejaVu Sans 2.37'),
              size=size, asc=asc, desc=desc)
        # Beside the room pictures, named by their content (kept a year).
        import hashlib, glob
        data = open(out + '.woff2', 'rb').read()
        for old in glob.glob('../../rooms/' + out + '.*.woff2'):
            os.remove(old)
        open('../../rooms/%s.%s.woff2' % (out, hashlib.sha256(data).hexdigest()[:8]), 'wb').write(data)
        os.remove(out + '.woff2'); os.remove(out + '.ttf')

# Players' text styles in the room chat (Chat's menu, everyone sees them;
# Antonio, 2026-12-02): one step smaller or larger than the Zone's 13 px, each
# its own family, Zone Chat Pixel <N>. Regular is Liberation Sans at the size;
# Bold is DejaVu Sans Bold a pixel under it, as 13's is 12, so the steps match.
# Lines are 14 and 18 px (13's is 16), the baseline 4 px up as on 13.
CHAT = [  # (css px, regular raster px, bold raster px, ascent, line)
    (11, 11, 10, 10, 14),
    (15, 15, 14, 14, 18),
]
def chat():
    import hashlib, glob
    for size, rp, bp, asc, line in CHAT:
        for w, src, px, notice in ((400, L + 'LiberationSans-Regular.ttf', rp, LS),
                                   (700, D + 'DejaVuSans-Bold.ttf', bp, DV.replace('DejaVu Sans 2.37', 'DejaVu Sans Bold 2.37'))):
            out = 'zone-chat-pixel-%d-%d' % (size, w)
            build(src, px, 'Zone Chat Pixel %d' % size, 'Bold' if w >= 700 else 'Regular', w, out, notice,
                  size=size, asc=asc, desc=line - asc)
            # Beside the room pictures, named by their content (kept a year).
            data = open(out + '.woff2', 'rb').read()
            for old in glob.glob('../../rooms/' + out + '.*.woff2'):
                os.remove(old)
            open('../../rooms/%s.%s.woff2' % (out, hashlib.sha256(data).hexdigest()[:8]), 'wb').write(data)
            os.remove(out + '.woff2'); os.remove(out + '.ttf')

if __name__ == '__main__' and sys.argv[1:] == ['room']:
    room()

if __name__ == '__main__' and sys.argv[1:] == ['chat']:
    chat()

if __name__ == '__main__' and sys.argv[1:] not in (['room'], ['chat']):
  build('/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf', 13, 'Zone Chat Pixel', 'Regular', 400, 'zone-chat-pixel-regular',
      'Pixel rendering of Liberation Sans 2.1.5: Digitized data copyright (c) 2010 Google Corporation. Copyright (c) 2012 Red Hat, Inc. '
      'Licensed under the SIL Open Font License, Version 1.1 (OFL.txt). Not Liberation Sans.')
  build('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf', 12, 'Zone Chat Pixel', 'Bold', 700, 'zone-chat-pixel-bold',
      'Pixel rendering of DejaVu Sans Bold 2.37: Copyright (c) 2003 by Bitstream, Inc. All Rights Reserved. Copyright (c) 2006 by Tavmjong Bah. '
      'DejaVu changes are in public domain. Bitstream Vera Fonts license (LICENSE-Bitstream-Vera.txt). Not Bitstream Vera, Arev or DejaVu.')
