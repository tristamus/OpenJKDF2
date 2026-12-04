#ifndef _JKGUIHDFONT_H
#define _JKGUIHDFONT_H

#include "types.h"

// Added: HD menu fonts, the browser build only, with the HD menu pictures (jkGUIHd.h: the same
// box, Setup > Display > Advanced > HD Menus and Backgrounds). In Jedi Knight and Mysteries of the
// Sith, the menu text the game draws at 640x480 in its own fonts (small0, small1, med0, med1,
// med2, large0, large1, large2) is drawn from fonts 4 times as sharp (Jedi Knight's from the
// "Jedi Knight Hi-Res Fonts" zip, Mysteries of the Sith's Shimstock's), which the game fetches
// from beside the page (index.html's HD_MENU_FONTS) when the box is ticked. Only the game's own
// fonts in the menus' own colours are covered: other text stays as the game draws it. See
// jkGUIHdFont.c.

#define JKGUIHDFONT_NUM_FONTS (8)

// A letter's place: x and width in the game's font strip, x and y in the HD font's atlas
// (made by packaging/wasm/make-hd-fonts.py).
typedef struct jkGuiHdFontGlyph
{
    int16_t texX, width;
    int16_t atlasX, atlasY;
} jkGuiHdFontGlyph;

typedef struct jkGuiHdFontInfo
{
    const char* name;
    int stripW, stripH;   // the game's font strip
    uint32_t check;       // jkGuiHdFont_Check of the game's own font
    int atlasW, atlasH;   // the HD font's atlas
    int nGlyphs;          // its letters, left to right in the strip
    const jkGuiHdFontGlyph* aGlyphs;
} jkGuiHdFontInfo;

// A letter to draw from an HD font: the part of the 640x480 menu it covers, and the part of its
// font's atlas (in the atlas's pixels).
typedef struct jkGuiHdFontQuad
{
    int font;
    int x, y, w, h;
    int u, v, uw, vh;
} jkGuiHdFontQuad;

// stdFont (stdFont.c), before it copies a letter of the font from rect of its strip to x, y of
// vbuf: notes the letter when it's one of the covered fonts going into the menu buffer.
void jkGuiHdFont_NoteGlyph(tVBuffer* vbuf, stdFont* pFont, int x, int y, const rdRect* rect, int alpha);

// For the menu present (std3D_DrawMenu), around its upload of the menu buffer (its 640x480
// part, pMenu, a row every pitch bytes). jkGuiHdFont_Find: which HD fonts the menu is showing
// letters of (a bit for each, 0 when none, the box is off or it's not the game's own fonts or
// colours). jkGuiHdFont_Begin: with aTexReady[font] set for each HD font that's ready to draw,
// puts what's under those letters in place of them, so that what goes up is the menu without
// them, and gives the letters to draw over it (no more than maxQuads); the count.
// jkGuiHdFont_End: puts the letters back (the game's buffer is as it was).
uint32_t jkGuiHdFont_Find(const uint8_t* pMenu, int pitch);
int jkGuiHdFont_Begin(uint8_t* pMenu, int pitch, const int aTexReady[JKGUIHDFONT_NUM_FONTS],
                      jkGuiHdFontQuad* aQuads, int maxQuads);
void jkGuiHdFont_End(uint8_t* pMenu, int pitch);
// An HD font's atlas's size, 0 for no such font.
int jkGuiHdFont_GetAtlasSize(int font, int* pW, int* pH);
// The notes go (the box was turned off, or the game changed).
void jkGuiHdFont_Forget(void);

#endif // _JKGUIHDFONT_H
