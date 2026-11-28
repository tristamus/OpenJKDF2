# Zone Chat Pixel

The room chat's font in `packaging/wasm/index.html` (its two `@font-face` rules, as base64).

The Zone's chat (1997–2004) was drawn by Windows with no smoothing: names in Arial 13 px, what was said in Verdana Bold 13 px, each letter the font's hinted 1-bit bitmap. Measured from a 2004 screenshot of the Jedi Knight room. This font is those kinds of bitmaps, from free look-alikes, made into square pixels, so a browser draws hard pixel edges where it would otherwise smooth them:

| Face | From | Raster size | Matches |
| --- | --- | --- | --- |
| Regular (400) | Liberation Sans 2.1.5 | 13 px | Arial 13 px (same widths and shapes when hinted) |
| Bold (700) | DejaVu Sans Bold 2.37 | 12 px | Verdana Bold 13 px (the screenshot's word widths) |

It's made for `font-size: 13px`: one of its pixels is one CSS pixel, with ascent 12 px and descent 4 px, so a 16 px line puts the baseline on a whole pixel. The page's `chatPixelFit` scales the log so a font pixel is a whole number of screen pixels (on a zoomed room window, Retina screens, phones) and moves the lines onto the screen's pixels.

Characters: U+0020–007E, U+00A0–017F, and ‘ ’ “ ” – — … • € ™ ‹ ›. Anything else falls back to Arial.

## Building

```
pip install freetype-py fonttools brotli
python3 build.py
```

It reads `/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf` and `/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf` (Debian's fonts-liberation 2.1.5 and fonts-dejavu-core 2.37) and writes `zone-chat-pixel-regular` and `zone-chat-pixel-bold` (`.ttf` and `.woff2`). Put each `.woff2` in index.html with `base64 -w0`.

## Licences

- Regular: SIL Open Font License 1.1, [OFL.txt](OFL.txt). "Liberation" (and Google's "Arimo", "Tinos", "Cousine") are Reserved Font Names, so this one has its own name.
- Bold: the Bitstream Vera Fonts license, [LICENSE-Bitstream-Vera.txt](LICENSE-Bitstream-Vera.txt); a changed font can't be called Bitstream or Vera. DejaVu's changes are public domain.

Each face carries its notice in its name table.
