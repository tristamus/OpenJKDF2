#!/usr/bin/env python3
# Makes the HD menu fonts (Setup > Display > Advanced > HD Menus and Backgrounds, with the HD
# pictures), which the game fetches from beside the page when the box is ticked, from the sft/
# folder of a zip: "Jedi Knight Hi-Res Fonts" for Jedi Knight, the "MotS Hi-Res Backgrounds" zip
# (Shimstock's, based on JKLE_Cougar's) for Mysteries of the Sith. Each has small0, small1, med0,
# med1, med2, large0, large1 and large2.png, each the game's font strip (ui/sft/<name>.sft) drawn
# 4 times as large, in its colours, on a clear background.
# Needs Python 3 with Pillow (WebP) and numpy, and the game's ui/sft fonts and ui/bm/bkMain.bm,
# read from its GOB (Jedi Knight's Resource/Res1hi.gob, Mysteries of the Sith's JKMsndLO.goo: the
# game's own; nothing of them is written out but where each letter is in the strip, and checks).
#
#   python3 -I packaging/wasm/make-hd-fonts.py <zip> <Res1hi.gob or JKMsndLO.goo> <repo root> [jk|mots]
#
# For the game named (mots if none), writes:
# - packaging/wasm/rooms/hdfont-<game>-<name>.<8 hex>.webp: each font's letters cut from its HD
#   strip (one 4096-wide strip is too wide for many graphics cards) and laid out in rows at most
#   4096 wide, PAD pixels apart, the clear pixels around each letter given its colours so the
#   letter's edges stay its colours when drawn smaller. WebP, lossless; named by their content
#   like the room pictures. That game's earlier ones there are removed.
# - That game's list in HD_MENU_FONTS in packaging/wasm/index.html (the other game's is kept): the
#   files, in the order above.
# - src/Gui/jkGUIHdFont_jkdata.h (Jedi Knight) or src/Gui/jkGUIHdFont_motsdata.h (Mysteries of the
#   Sith): for each font, its strip's size, a check of the strip (so a mod's or another language's
#   fonts aren't covered), the atlas's size and where each letter is in the strip and in the atlas;
#   and a check of the menu colours the fonts' colours are for (the menus' palette, entries 224 to
#   255).
import hashlib, io, os, re, struct, sys, zipfile
import numpy as np
from PIL import Image

FONTS = ['small0', 'small1', 'med0', 'med1', 'med2', 'large0', 'large1', 'large2']
SCALE = 4
PAD = 8
ATLAS_W = 4096
GAMES = {
    'jk': {'header': 'jkGUIHdFont_jkdata.h', 'tag': 'Jk', 'macro': 'JK'},
    'mots': {'header': 'jkGUIHdFont_motsdata.h', 'tag': 'Mots', 'macro': 'MOTS'},
}


def fnv(data, h=0x811c9dc5):
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xffffffff
    return h


def gob(path):
    f = open(path, 'rb')
    d = f.read(12)
    if d[:4] != b'GOB ':
        sys.exit(f'{path}: not a GOB')
    idx = struct.unpack('<I', d[8:12])[0]
    f.seek(idx)
    n = struct.unpack('<I', f.read(4))[0]
    files = {}
    for _ in range(n):
        off, size = struct.unpack('<II', f.read(8))
        name = f.read(128).split(b'\0')[0].decode('latin1').lower().replace('/', '\\')
        files[name] = (off, size)

    def read(name):
        if name not in files:
            sys.exit(f'{path}: no {name}')
        off, size = files[name]
        f.seek(off)
        return f.read(size)
    return read


def bm_mips(bm):
    if bm[:4] != b'BM  ':
        sys.exit('not a BM')
    pal_fmt, num_mips = struct.unpack('<II', bm[12:20])
    bpp = struct.unpack('<I', bm[36:40])[0]
    p, mips = 0x80, []
    for _ in range(num_mips):
        w, h = struct.unpack('<II', bm[p:p + 8])
        p += 8
        mips.append((w, h, bm[p:p + w * h * bpp // 8]))
        p += w * h * bpp // 8
    pal = bm[p:p + 768] if pal_fmt & 2 else None
    return mips, pal


# The font as stdFont_Load reads it: the strip (8-bit), and each charset's first and last
# character and their (x in the strip, width) entries, in the file's order
def sft(data):
    if data[:4] != b'SFNT' or struct.unpack('<I', data[4:8])[0] != 10:
        sys.exit('not a version 10 SFNT')
    ncs = struct.unpack('<i', data[20:24])[0]
    p, charsets = 40, []
    for _ in range(ncs):
        first, last = struct.unpack('<HH', data[p:p + 4])
        p += 4
        ents = [struct.unpack('<ii', data[p + 8 * i:p + 8 * i + 8]) for i in range(last - first + 1)]
        p += 8 * (last - first + 1)
        charsets.append((first, last, ents))
    mips, _ = bm_mips(data[p:])
    w, h, px = mips[0]
    return w, h, px, charsets


# What jkGuiHdFont_Check (jkGUIHdFont.c) works out from the font the game loaded
def font_check(w, h, px, charsets):
    c = fnv(px[:w * h])
    for first, last, ents in charsets:
        c = fnv(struct.pack('<HH', first, last), c)
        for x, wd in ents:
            c = fnv(struct.pack('<ii', x, wd), c)
    return c


# The clear pixels take the colours of the letter nearest them (by spreading the colours out one
# pixel at a time), so drawing the letter smaller doesn't darken its edges
def bleed(a):
    rgb = a[..., :3].astype(np.float64)
    have = a[..., 3] > 0
    for _ in range(PAD + 2):
        if have.all():
            break
        s = np.zeros_like(rgb)
        n = np.zeros(have.shape)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (-1, 1), (1, -1), (1, 1)):
            m = np.roll(np.roll(have, dy, 0), dx, 1)
            v = np.roll(np.roll(rgb, dy, 0), dx, 1)
            if dy == -1: m[-1, :] = False
            if dy == 1: m[0, :] = False
            if dx == -1: m[:, -1] = False
            if dx == 1: m[:, 0] = False
            s += v * m[..., None]
            n += m
        new = ~have & (n > 0)
        rgb[new] = s[new] / n[new][:, None]
        have = have | new
    # Any left (far from every letter): the letters' mean colour
    if not have.all() and (a[..., 3] > 0).any():
        rgb[~have] = a[..., :3][a[..., 3] > 0].mean(0)
    out = a.copy()
    out[..., :3] = np.clip(np.round(rgb), 0, 255).astype(np.uint8)
    return out


def main():
    if len(sys.argv) not in (4, 5):
        sys.exit('usage: make-hd-fonts.py <zip> <Res1hi.gob or JKMsndLO.goo> <repo root> [jk|mots]')
    zpath, goo, root = sys.argv[1:4]
    game = sys.argv[4] if len(sys.argv) > 4 else 'mots'
    if game not in GAMES:
        sys.exit(f'{game}: jk or mots')
    G = GAMES[game]
    file_re = r'hdfont-' + game + r'-([a-z0-9]+)\.([0-9a-f]{8})\.webp'
    z = zipfile.ZipFile(zpath)
    read = gob(goo)
    out = os.path.join(root, 'packaging', 'wasm', 'rooms')

    _, pal = bm_mips(read('ui\\bm\\bkmain.bm'))
    pal_check = fnv(pal[224 * 3:256 * 3])

    for f in os.listdir(out):
        if re.fullmatch(file_re, f):
            os.remove(os.path.join(out, f))

    rows, files = [], {}
    for name in FONTS:
        w, h, px, charsets = sft(read(f'ui\\sft\\{name}.sft'))
        zi = [i for i in z.infolist() if i.filename.lower() == f'sft/{name}.png']
        if not zi:
            sys.exit(f'sft/{name}.png is not in the zip')
        hd = Image.open(io.BytesIO(z.read(zi[0]))).convert('RGBA')
        if hd.size != (w * SCALE, h * SCALE):
            sys.exit(f'sft/{name}.png is {hd.size}, not 4 times the strip {w}x{h}')
        A = np.asarray(hd)

        # Each letter's place in the strip, once each, left to right
        boxes = sorted({(x, wd) for _, _, ents in charsets for x, wd in ents if wd > 0 and 0 <= x and x + wd <= w})
        for (x0, w0), (x1, w1) in zip(boxes, boxes[1:]):
            if x1 < x0 + w0:
                sys.exit(f'{name}: letters at {x0} and {x1} overlap')

        # Rows at most ATLAS_W wide, PAD between letters and around them
        gh = h * SCALE
        places, cx, cy = [], PAD, PAD
        for x, wd in boxes:
            gw = wd * SCALE
            if cx + gw + PAD > ATLAS_W:
                cx, cy = PAD, cy + gh + PAD
            places.append((x, wd, cx, cy))
            cx += gw + PAD
        aw = ATLAS_W if cy > PAD else cx
        ah = cy + gh + PAD
        atlas = np.zeros((ah, aw, 4), np.uint8)
        for x, wd, ax, ay in places:
            atlas[ay:ay + gh, ax:ax + wd * SCALE] = A[:, x * SCALE:(x + wd) * SCALE]
        atlas = bleed(atlas)
        b = io.BytesIO()
        Image.fromarray(atlas, 'RGBA').save(b, 'WEBP', lossless=True, quality=100, method=6, exact=True)
        data = b.getvalue()
        fname = f'hdfont-{game}-{name}.{hashlib.sha256(data).hexdigest()[:8]}.webp'
        with open(os.path.join(out, fname), 'wb') as f:
            f.write(data)
        files[name] = 'rooms/' + fname
        rows.append((name, w, h, font_check(w, h, px, charsets), aw, ah, places))
        print(name, f'strip {w}x{h}', f'{len(places)} letters', f'atlas {aw}x{ah}', f'{len(data)} bytes', file=sys.stderr)

    T, M = G['tag'], G['macro']
    with open(os.path.join(root, 'src', 'Gui', G['header']), 'w') as f:
        f.write(f'// Made by packaging/wasm/make-hd-fonts.py with the HD fonts (packaging/wasm/rooms/hdfont-{game}-*).\n')
        f.write('// The menus\' colours the fonts\' colours are for: a check of the palette\'s entries 224 to 255.\n')
        f.write(f'#define JKGUIHDFONT_{M}_PALETTE_CHECK (0x{pal_check:08x}u)\n\n')
        f.write('// Each font\'s letters: x and width in the strip, x and y in the atlas.\n')
        for name, w, h, c, aw, ah, places in rows:
            f.write(f'static const jkGuiHdFontGlyph jkGuiHdFont_aGlyphs{T}_{name}[{len(places)}] = {{\n')
            for i in range(0, len(places), 6):
                f.write('    ' + ' '.join(f'{{{x},{wd},{ax},{ay}}},' for x, wd, ax, ay in places[i:i + 6]) + '\n')
            f.write('};\n')
        f.write('\n// Each font: its name, its strip\'s width and height and check, the atlas\'s width and height,\n'
                '// its letters.\n')
        f.write(f'static const jkGuiHdFontInfo jkGuiHdFont_aInfo{T}[JKGUIHDFONT_NUM_FONTS] = {{\n')
        for name, w, h, c, aw, ah, places in rows:
            f.write(f'    {{ "{name}", {w}, {h}, 0x{c:08x}u, {aw}, {ah}, {len(places)}, jkGuiHdFont_aGlyphs{T}_{name} }},\n')
        f.write('};\n')

    page = os.path.join(root, 'packaging', 'wasm', 'index.html')
    html = open(page, encoding='utf-8').read()
    m = re.search(r"( *)var HD_MENU_FONTS = \{\n(.*?)\n *\};\n", html, re.S)
    if not m:
        sys.exit('index.html has no HD_MENU_FONTS')
    ind = m.group(1)
    # The lists there now, by game (the other game's is kept as it is)
    lists = {g: re.findall(r"'(rooms/[^']+)'", body)
             for g, body in re.findall(r"'(\w+)': \[(.*?)\]", m.group(2), re.S)}
    lists[game] = [files[n] for n in FONTS]
    block = (ind + 'var HD_MENU_FONTS = {\n' +
             ',\n'.join(ind + f"  '{g}': [\n" + ',\n'.join(ind + f"    '{u}'" for u in lists[g]) + '\n' + ind + '  ]'
                         for g in GAMES if g in lists) +
             '\n' + ind + '};\n')
    with open(page, 'w', encoding='utf-8', newline='') as f:
        f.write(html[:m.start()] + block + html[m.end():])

main()
