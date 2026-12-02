# Zone Chat Pixel

The room chat's font in `packaging/wasm/index.html` (its two `@font-face` rules, as base64).

The Zone's chat (1997–2004) was drawn by Windows with no smoothing: names in Arial 13 px, what was said in Verdana Bold 13 px, each letter the font's hinted 1-bit bitmap. Measured from a 2004 screenshot of the Jedi Knight room. This font is those kinds of bitmaps, from free look-alikes, made into square pixels, so a browser draws hard pixel edges where it would otherwise smooth them:

| Face | From | Raster size | Matches |
| --- | --- | --- | --- |
| Regular (400) | Liberation Sans 2.1.5 | 13 px | Arial 13 px (same widths and shapes when hinted) |
| Bold (700) | DejaVu Sans Bold 2.37 | 12 px | Verdana Bold 13 px (the screenshot's word widths) |

It's made for `font-size: 13px`: one of its pixels is one CSS pixel, with ascent 12 px and descent 4 px, so a 16 px line puts the baseline on a whole pixel. The page's `chatPixelFit` scales the log so a font pixel is a whole number of screen pixels (on a zoomed room window, Retina screens, phones) and moves the lines onto the screen's pixels.

Characters: U+0020–007E, U+00A0–017F, and ‘ ’ “ ” – — … • € ™ ‹ ›. Anything else falls back to Arial.

## Zone Room Pixel (the whole room window in Classic)

Classic text (Room text in the room window's Chat menu, the default since 2026-11-28) draws all of the room window that way. A pixel font is only sharp at its own size, so there's one family per size the room uses, `Zone Room Pixel <N>` (and `Zone Room Pixel Tahoma 12` for the toolbar and status line), each Verdana at N px made from DejaVu Sans at the size whose hinted widths and heights come closest:

| Verdana | 9 bold | 10 | 10 bold | 11 | 11 bold | 12 | 12 bold | 13 | 13 bold | 14 | 14 bold | 15 bold |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| DejaVu Sans | 9 | 10 | 10 | 11 | 11 | 12 | 11 | 13 | 12 | 14 | 14 | 15 |

Line heights are Verdana's (ascent 2059, descent 430 of 2048, rounded), so the layout doesn't move. They're files in `../../rooms/`, named by their content like the room pictures, so a browser only fetches them in Classic and keeps them a year. The `#room.classic` rules in index.html give each part of the window the family made for its size, and `roomScale` grows the window only by whole screen pixels in Classic (not at all on a 1x screen, to 150% on a 2x one).

## Players' text styles (Zone Chat Pixel 11 and 15)

A player can pick their chat text one step smaller or larger than the Zone's 13 px (Your text size in the room window's Chat menu; everyone sees it, and the lobby takes no other sizes). Each size is its own family, made the same way, in `../../rooms/` named by content like the room fonts, so a browser only fetches one when a line uses it:

| Family | Regular (400) | Bold (700) | Line |
| --- | --- | --- | --- |
| Zone Chat Pixel 11 | Liberation Sans 11 px | DejaVu Sans Bold 10 px | 14 px |
| Zone Chat Pixel 15 | Liberation Sans 15 px | DejaVu Sans Bold 14 px | 18 px |

Bold is a pixel under the size, as 13's is 12, so the three sizes step evenly.

## Building

```
pip install freetype-py fonttools brotli
python3 build.py
```

It reads `/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf` and `/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf` (Debian's fonts-liberation 2.1.5 and fonts-dejavu-core 2.37) and writes `zone-chat-pixel-regular` and `zone-chat-pixel-bold` (`.ttf` and `.woff2`). Put each `.woff2` in index.html with `base64 -w0`. `python3 build.py room` makes the room fonts into `../../rooms/` (the same input makes the same names); put new names in index.html's Classic `@font-face` rules. `python3 build.py chat` does the same for the chat's other sizes.

## Licences

- Regular, and Zone Room Pixel Tahoma 12: SIL Open Font License 1.1, [OFL.txt](OFL.txt). "Liberation" (and Google's "Arimo", "Tinos", "Cousine") are Reserved Font Names, so this one has its own name.
- Bold, and the other Zone Room Pixel fonts: the Bitstream Vera Fonts license, [LICENSE-Bitstream-Vera.txt](LICENSE-Bitstream-Vera.txt); a changed font can't be called Bitstream or Vera. DejaVu's changes are public domain.

Each face carries its notice in its name table.
