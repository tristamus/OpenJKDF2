#include "Gui/jkGUIHdFont.h"

#include "Gui/jkGUIHd.h"
#include "Gui/jkGUI.h"
#include "General/stdBitmap.h"
#include "General/stdFont.h"
#include "Win95/stdDisplay.h"
#include "Main/Main.h"
#include "stdPlatform.h"
#include "jk.h"

// Added: HD menu fonts (see jkGUIHdFont.h). The engine side: which letters of the covered fonts
// the menu buffer is showing, and where.
//
// Each letter one of the covered fonts copies into the menu buffer's 640x480 part is noted
// (jkGuiHdFont_NoteGlyph, from stdFont): its font, where it went and the part of the strip it
// came from. For each pixel a letter covers, the pixel under it is kept too (aUnder), with the
// letter's pixel (aWritten): when a letter is drawn over a letter still there (the same text
// drawn again), what's kept under it is what was under that one. At each present, a letter
// counts as shown only when every one of its pixels in the buffer is still its own (anything
// drawn over it, or the menu's background put back over it, and it's gone); those are the
// letters drawn from the HD fonts, with what was under them put in their place in what goes up.

#if defined(ARCH_WASM) && defined(SDL2_RENDER)

#include <emscripten.h>
#include "SDL2_helper.h"

// jkGuiHdFont_aInfoJk and JKGUIHDFONT_JK_PALETTE_CHECK (Jedi Knight), jkGuiHdFont_aInfoMots and
// JKGUIHDFONT_MOTS_PALETTE_CHECK (Mysteries of the Sith), made by packaging/wasm/make-hd-fonts.py
#include "Gui/jkGUIHdFont_jkdata.h"
#include "Gui/jkGUIHdFont_motsdata.h"

#define JKGUIHDFONT_W (640)
#define JKGUIHDFONT_H (480)
#define JKGUIHDFONT_SCALE (4)
// Letters noted at once (a menu shows a few hundred)
#define JKGUIHDFONT_MAX_NOTES (4096)

typedef struct jkGuiHdFontNote
{
    int16_t font;
    int16_t x, y;        // where it went in the menu buffer
    int16_t sx, sy;      // the part of the strip it came from
    int16_t w, h;
    int16_t glyph;       // its letter in jkGuiHdFontInfo.aGlyphs
    uint8_t bShown;      // jkGuiHdFont_Find: every pixel of it still there
    uint8_t bSwapped;    // jkGuiHdFont_Begin: what was under it put in its place
} jkGuiHdFontNote;

typedef struct jkGuiHdFontState
{
    const stdFont* pFont;   // the font the check was made on
    const void* pPixels;    // and its strip's pixels then
    int bMots;              // and the game it was made for (Main_bMotsCompat)
    int bOwn;               // it's the game's own font
} jkGuiHdFontState;

static jkGuiHdFontNote* jkGuiHdFont_aNotes = NULL;
static int jkGuiHdFont_numNotes = 0;
static uint8_t* jkGuiHdFont_aUnder = NULL;   // 640x480: the pixel under the letter there
static uint8_t* jkGuiHdFont_aWritten = NULL; // 640x480: the letter's pixel there, 0 for none
static jkGuiHdFontState jkGuiHdFont_aState[JKGUIHDFONT_NUM_FONTS];
static int jkGuiHdFont_aOffered[2] = { -1, -1 }; // Jedi Knight's, Mysteries of the Sith's; -1: not asked yet

// Whether the page names the game's HD fonts (index.html's HD_MENU_FONTS: jk for Jedi Knight,
// mots for Mysteries of the Sith)
EM_JS(int, jkGuiHdFont_wasmOffered, (int n, int bMots), {
  var hd = Module.jkHdMenus, f = hd && hd.fonts, l = f && f[bMots ? 'mots' : 'jk'];
  return Array.isArray(l) && l.length === n ? 1 : 0;
});

static int jkGuiHdFont_IsMots(void)
{
    return Main_bMotsCompat ? 1 : 0;
}

// The game's HD fonts
static const jkGuiHdFontInfo* jkGuiHdFont_Info(int font)
{
    return jkGuiHdFont_IsMots() ? &jkGuiHdFont_aInfoMots[font] : &jkGuiHdFont_aInfoJk[font];
}

int jkGuiHdFont_GetAtlasSize(int font, int* pW, int* pH)
{
    if (font < 0 || font >= JKGUIHDFONT_NUM_FONTS)
        return 0;
    *pW = jkGuiHdFont_Info(font)->atlasW;
    *pH = jkGuiHdFont_Info(font)->atlasH;
    return 1;
}

// The box ticked (not in Droidworks: jkGuiHd_IsEnabled), with the page's HD fonts for the game
static int jkGuiHdFont_IsOn(void)
{
    if (!jkGuiHd_IsEnabled())
        return 0;
    int bMots = jkGuiHdFont_IsMots();
    if (jkGuiHdFont_aOffered[bMots] < 0)
    {
        jkGuiHdFont_aOffered[bMots] = jkGuiHdFont_wasmOffered(JKGUIHDFONT_NUM_FONTS, bMots);
        stdPlatform_Printf("OpenJKDF2: HD menu fonts for %s %s\n", bMots ? "Mysteries of the Sith" : "Jedi Knight",
                           jkGuiHdFont_aOffered[bMots] ? "offered" : "not offered");
    }
    return jkGuiHdFont_aOffered[bMots];
}

static const uint8_t* jkGuiHdFont_StripPixels(const stdFont* pFont, int* pW, int* pH, int* pPitch)
{
    if (!pFont || !pFont->pBitmap || !pFont->pBitmap->mipSurfaces || pFont->pBitmap->numMips < 1)
        return NULL;
    const tVBuffer* pBuf = pFont->pBitmap->mipSurfaces[0];
    if (!pBuf || !pBuf->sdlSurface || !pBuf->sdlSurface->pixels || pBuf->format.format.bpp != 8)
        return NULL;
    *pW = pBuf->format.width;
    *pH = pBuf->format.height;
    *pPitch = (int)pBuf->format.rowSize;
    if (*pPitch < *pW)
        return NULL;
    return (const uint8_t*)pBuf->sdlSurface->pixels;
}

static uint32_t jkGuiHdFont_Fnv(uint32_t h, const void* p, size_t n)
{
    const uint8_t* b = (const uint8_t*)p;
    for (size_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 0x01000193u;
    return h;
}

// The font's strip and its letters' places (each charset's first and last character and
// entries, in the file's order: charsetHead, then each previous), as make-hd-fonts.py works it out
static uint32_t jkGuiHdFont_Check(const stdFont* pFont, const uint8_t* pPixels, int w, int h, int pitch)
{
    uint32_t c = 0x811c9dc5u;
    for (int y = 0; y < h; y++)
        c = jkGuiHdFont_Fnv(c, pPixels + y * pitch, (size_t)w);
    for (const stdFontCharset* cs = &pFont->charsetHead; cs; cs = cs->previous)
    {
        uint16_t range[2] = { cs->charFirst, cs->charLast };
        c = jkGuiHdFont_Fnv(c, range, sizeof(range));
        for (int i = 0; i <= (int)cs->charLast - (int)cs->charFirst; i++)
        {
            int32_t e[2] = { cs->pEntries[i].glyphTexX, cs->pEntries[i].glyphWidth };
            c = jkGuiHdFont_Fnv(c, e, sizeof(e));
        }
    }
    return c;
}

// Which covered font it is (jkGui_stdFonts 0 to 7: small0, small1, med0, med1, med2, large0,
// large1, large2), if it's the game's own; else -1
static int jkGuiHdFont_FontOf(const stdFont* pFont)
{
    int font = -1;
    for (int i = 0; i < JKGUIHDFONT_NUM_FONTS; i++)
    {
        if (jkGui_stdFonts[i] == pFont)
        {
            font = i;
            break;
        }
    }
    if (font < 0)
        return -1;
    int w = 0, h = 0, pitch = 0;
    const uint8_t* pPixels = jkGuiHdFont_StripPixels(pFont, &w, &h, &pitch);
    if (!pPixels)
        return -1;
    jkGuiHdFontState* pState = &jkGuiHdFont_aState[font];
    if (pState->pFont != pFont || pState->pPixels != pPixels || pState->bMots != jkGuiHdFont_IsMots())
    {
        const jkGuiHdFontInfo* pInfo = jkGuiHdFont_Info(font);
        pState->pFont = pFont;
        pState->pPixels = pPixels;
        pState->bMots = jkGuiHdFont_IsMots();
        pState->bOwn = w == pInfo->stripW && h == pInfo->stripH && jkGuiHdFont_Check(pFont, pPixels, w, h, pitch) == pInfo->check;
        stdPlatform_Printf("OpenJKDF2: HD menu fonts: %s is %s\n", pInfo->name,
                           pState->bOwn ? "the game's own, covered" : "not the game's own, left as it is");
    }
    return pState->bOwn ? font : -1;
}

// The letter of the font whose place in the strip has sx..sx+w, or -1
static int jkGuiHdFont_GlyphAt(int font, int sx, int w)
{
    const jkGuiHdFontInfo* pInfo = jkGuiHdFont_Info(font);
    int lo = 0, hi = pInfo->nGlyphs - 1, found = -1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (pInfo->aGlyphs[mid].texX <= sx)
        {
            found = mid;
            lo = mid + 1;
        }
        else
            hi = mid - 1;
    }
    if (found < 0 || sx + w > pInfo->aGlyphs[found].texX + pInfo->aGlyphs[found].width)
        return -1;
    return found;
}

void jkGuiHdFont_Forget(void)
{
    jkGuiHdFont_numNotes = 0;
    if (jkGuiHdFont_aWritten)
        memset(jkGuiHdFont_aWritten, 0, JKGUIHDFONT_W * JKGUIHDFONT_H);
}

// Whether every pixel of the letter is still its own in the menu buffer
static int jkGuiHdFont_IsShown(const jkGuiHdFontNote* pNote, const uint8_t* pMenu, int pitch)
{
    int sw = 0, sh = 0, spitch = 0;
    const uint8_t* pStrip = jkGuiHdFont_StripPixels(jkGui_stdFonts[pNote->font], &sw, &sh, &spitch);
    if (!pStrip || pNote->sx + pNote->w > sw || pNote->sy + pNote->h > sh)
        return 0;
    int any = 0;
    for (int j = 0; j < pNote->h; j++)
    {
        const uint8_t* s = pStrip + (pNote->sy + j) * spitch + pNote->sx;
        const uint8_t* m = pMenu + (pNote->y + j) * pitch + pNote->x;
        for (int i = 0; i < pNote->w; i++)
        {
            if (!s[i])
                continue;
            if (m[i] != s[i])
                return 0;
            any = 1;
        }
    }
    return any;
}

// Keeps only the letters still shown (pMenu, the menu buffer as it is now)
static void jkGuiHdFont_Sweep(const uint8_t* pMenu, int pitch)
{
    int n = 0;
    for (int i = 0; i < jkGuiHdFont_numNotes; i++)
    {
        jkGuiHdFontNote* pNote = &jkGuiHdFont_aNotes[i];
        if (jkGui_stdFonts[pNote->font] && jkGuiHdFont_FontOf(jkGui_stdFonts[pNote->font]) == pNote->font
            && jkGuiHdFont_IsShown(pNote, pMenu, pitch))
        {
            pNote->bShown = 1;
            jkGuiHdFont_aNotes[n++] = *pNote;
        }
    }
    jkGuiHdFont_numNotes = n;
}

// The menu buffer's 640x480 part, or NULL
static uint8_t* jkGuiHdFont_MenuPixels(tVBuffer* vbuf, int* pPitch)
{
    if (vbuf != &Video_menuBuffer || !vbuf->sdlSurface || !vbuf->sdlSurface->pixels || vbuf->format.format.bpp != 8)
        return NULL;
    if (vbuf->format.width < JKGUIHDFONT_W || vbuf->format.height < JKGUIHDFONT_H)
        return NULL;
    SDL_Surface* pSurf = vbuf->sdlSurface;
    int pitch = (int)vbuf->format.rowSize;
    if (pitch < JKGUIHDFONT_W || pSurf->w < JKGUIHDFONT_W || pSurf->h < JKGUIHDFONT_H
        || (long long)pitch * (JKGUIHDFONT_H - 1) + JKGUIHDFONT_W > (long long)pSurf->pitch * pSurf->h)
        return NULL;
    *pPitch = pitch;
    return (uint8_t*)pSurf->pixels;
}

void jkGuiHdFont_NoteGlyph(tVBuffer* vbuf, stdFont* pFont, int x, int y, const rdRect* rect, int alpha)
{
    (void)alpha;
    if (!rect || vbuf != &Video_menuBuffer || !jkGuiHdFont_IsOn())
        return;
    int font = jkGuiHdFont_FontOf(pFont);
    if (font < 0)
        return;
    int pitch = 0;
    uint8_t* pMenu = jkGuiHdFont_MenuPixels(vbuf, &pitch);
    int sw = 0, sh = 0, spitch = 0;
    const uint8_t* pStrip = jkGuiHdFont_StripPixels(pFont, &sw, &sh, &spitch);
    if (!pMenu || !pStrip)
        return;

    // What stdDisplay_VBufferCopy copies: the rect, inside the strip and inside the menu's 640x480
    int sx = rect->x, sy = rect->y, w = rect->width, h = rect->height;
    if (sx < 0) { x -= sx; w += sx; sx = 0; }
    if (sy < 0) { y -= sy; h += sy; sy = 0; }
    if (sx + w > sw) w = sw - sx;
    if (sy + h > sh) h = sh - sy;
    if (x < 0) { sx -= x; w += x; x = 0; }
    if (y < 0) { sy -= y; h += y; y = 0; }
    if (x + w > JKGUIHDFONT_W) w = JKGUIHDFONT_W - x;
    if (y + h > JKGUIHDFONT_H) h = JKGUIHDFONT_H - y;
    if (w <= 0 || h <= 0)
        return;
    int glyph = jkGuiHdFont_GlyphAt(font, sx, w);
    if (glyph < 0)
        return;

    if (!jkGuiHdFont_aNotes)
    {
        jkGuiHdFont_aNotes = (jkGuiHdFontNote*)malloc(sizeof(jkGuiHdFontNote) * JKGUIHDFONT_MAX_NOTES);
        jkGuiHdFont_aUnder = (uint8_t*)malloc(JKGUIHDFONT_W * JKGUIHDFONT_H);
        jkGuiHdFont_aWritten = (uint8_t*)calloc(JKGUIHDFONT_W * JKGUIHDFONT_H, 1);
        if (!jkGuiHdFont_aNotes || !jkGuiHdFont_aUnder || !jkGuiHdFont_aWritten)
        {
            free(jkGuiHdFont_aNotes);
            free(jkGuiHdFont_aUnder);
            free(jkGuiHdFont_aWritten);
            jkGuiHdFont_aNotes = NULL;
            jkGuiHdFont_aUnder = jkGuiHdFont_aWritten = NULL;
            return;
        }
        jkGuiHdFont_numNotes = 0;
    }

    // Under each of its pixels: the pixel there, unless that's a letter's that's still there
    // (then what was under that one)
    int any = 0;
    for (int j = 0; j < h; j++)
    {
        const uint8_t* s = pStrip + (sy + j) * spitch + sx;
        const uint8_t* m = pMenu + (y + j) * pitch + x;
        int p = (y + j) * JKGUIHDFONT_W + x;
        for (int i = 0; i < w; i++, p++)
        {
            if (!s[i])
                continue;
            if (!jkGuiHdFont_aWritten[p] || jkGuiHdFont_aWritten[p] != m[i])
                jkGuiHdFont_aUnder[p] = m[i];
            jkGuiHdFont_aWritten[p] = s[i];
            any = 1;
        }
    }
    if (!any)
        return;

    for (int i = 0; i < jkGuiHdFont_numNotes; i++)
    {
        const jkGuiHdFontNote* pNote = &jkGuiHdFont_aNotes[i];
        if (pNote->font == font && pNote->x == x && pNote->y == y && pNote->sx == sx && pNote->sy == sy
            && pNote->w == w && pNote->h == h)
            return;
    }
    if (jkGuiHdFont_numNotes >= JKGUIHDFONT_MAX_NOTES)
        jkGuiHdFont_Sweep(pMenu, pitch);
    if (jkGuiHdFont_numNotes >= JKGUIHDFONT_MAX_NOTES)
        return;
    jkGuiHdFontNote* pNote = &jkGuiHdFont_aNotes[jkGuiHdFont_numNotes++];
    pNote->font = (int16_t)font;
    pNote->x = (int16_t)x;
    pNote->y = (int16_t)y;
    pNote->sx = (int16_t)sx;
    pNote->sy = (int16_t)sy;
    pNote->w = (int16_t)w;
    pNote->h = (int16_t)h;
    pNote->glyph = (int16_t)glyph;
    pNote->bShown = 0;
    pNote->bSwapped = 0;
}

// The menus' colours the HD fonts' colours are for (not the field log's, whose background has
// other colours there)
static int jkGuiHdFont_ColoursMatch(void)
{
    return jkGuiHdFont_Fnv(0x811c9dc5u, &stdDisplay_masterPalette[224], 32 * sizeof(rdColor24))
        == (jkGuiHdFont_IsMots() ? JKGUIHDFONT_MOTS_PALETTE_CHECK : JKGUIHDFONT_JK_PALETTE_CHECK);
}

uint32_t jkGuiHdFont_Find(const uint8_t* pMenu, int pitch)
{
    if (!jkGuiHdFont_numNotes || !pMenu || !jkGuiHdFont_IsOn() || !jkGuiHdFont_ColoursMatch())
        return 0;
    jkGuiHdFont_Sweep(pMenu, pitch);
    uint32_t fonts = 0;
    for (int i = 0; i < jkGuiHdFont_numNotes; i++)
        fonts |= 1u << jkGuiHdFont_aNotes[i].font;
    return fonts;
}

int jkGuiHdFont_Begin(uint8_t* pMenu, int pitch, const int aTexReady[JKGUIHDFONT_NUM_FONTS],
                      jkGuiHdFontQuad* aQuads, int maxQuads)
{
    int n = 0;
    for (int k = 0; k < jkGuiHdFont_numNotes; k++)
    {
        jkGuiHdFontNote* pNote = &jkGuiHdFont_aNotes[k];
        pNote->bSwapped = 0;
        if (!pNote->bShown || !aTexReady[pNote->font] || n >= maxQuads)
            continue;
        const jkGuiHdFontInfo* pInfo = jkGuiHdFont_Info(pNote->font);
        const jkGuiHdFontGlyph* g = &pInfo->aGlyphs[pNote->glyph];
        jkGuiHdFontQuad* q = &aQuads[n++];
        q->font = pNote->font;
        q->x = pNote->x;
        q->y = pNote->y;
        q->w = pNote->w;
        q->h = pNote->h;
        q->u = g->atlasX + (pNote->sx - g->texX) * JKGUIHDFONT_SCALE;
        q->v = g->atlasY + pNote->sy * JKGUIHDFONT_SCALE;
        q->uw = pNote->w * JKGUIHDFONT_SCALE;
        q->vh = pNote->h * JKGUIHDFONT_SCALE;
        pNote->bSwapped = 1;
    }
    // Every letter shown was checked first: one put away doesn't hide another over it
    for (int k = 0; k < jkGuiHdFont_numNotes; k++)
    {
        const jkGuiHdFontNote* pNote = &jkGuiHdFont_aNotes[k];
        if (!pNote->bSwapped)
            continue;
        int sw = 0, sh = 0, spitch = 0;
        const uint8_t* pStrip = jkGuiHdFont_StripPixels(jkGui_stdFonts[pNote->font], &sw, &sh, &spitch);
        for (int j = 0; j < pNote->h; j++)
        {
            const uint8_t* s = pStrip + (pNote->sy + j) * spitch + pNote->sx;
            uint8_t* m = pMenu + (pNote->y + j) * pitch + pNote->x;
            const uint8_t* u = jkGuiHdFont_aUnder + (pNote->y + j) * JKGUIHDFONT_W + pNote->x;
            for (int i = 0; i < pNote->w; i++)
                if (s[i])
                    m[i] = u[i];
        }
    }
    return n;
}

void jkGuiHdFont_End(uint8_t* pMenu, int pitch)
{
    // Each of those letters had every pixel its own (jkGuiHdFont_Find): they go back as they were
    for (int k = 0; k < jkGuiHdFont_numNotes; k++)
    {
        jkGuiHdFontNote* pNote = &jkGuiHdFont_aNotes[k];
        if (!pNote->bSwapped)
            continue;
        pNote->bSwapped = 0;
        int sw = 0, sh = 0, spitch = 0;
        const uint8_t* pStrip = jkGuiHdFont_StripPixels(jkGui_stdFonts[pNote->font], &sw, &sh, &spitch);
        for (int j = 0; j < pNote->h; j++)
        {
            const uint8_t* s = pStrip + (pNote->sy + j) * spitch + pNote->sx;
            uint8_t* m = pMenu + (pNote->y + j) * pitch + pNote->x;
            for (int i = 0; i < pNote->w; i++)
                if (s[i])
                    m[i] = s[i];
        }
    }
}

#else // !(ARCH_WASM && SDL2_RENDER)

void jkGuiHdFont_NoteGlyph(tVBuffer* vbuf, stdFont* pFont, int x, int y, const rdRect* rect, int alpha) {}
uint32_t jkGuiHdFont_Find(const uint8_t* pMenu, int pitch) { return 0; }
int jkGuiHdFont_Begin(uint8_t* pMenu, int pitch, const int aTexReady[JKGUIHDFONT_NUM_FONTS],
                      jkGuiHdFontQuad* aQuads, int maxQuads) { return 0; }
void jkGuiHdFont_End(uint8_t* pMenu, int pitch) {}
int jkGuiHdFont_GetAtlasSize(int font, int* pW, int* pH) { return 0; }
void jkGuiHdFont_Forget(void) {}

#endif // ARCH_WASM && SDL2_RENDER
