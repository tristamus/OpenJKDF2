#ifndef _JKGUIHD_H
#define _JKGUIHD_H

#include "types.h"

// Added: HD menu pictures (Setup > Display > Advanced > HD Menus and Backgrounds), the browser
// build only. With the box ticked, the menu backgrounds the game draws at 640x480 are drawn from
// sharper pictures the game fetches from beside the page (index.html's HD_MENU_PICTURES), in
// the 4:3 set or, on a wider window, the wide set, which reaches past the 4:3 menu to the
// window's sides (up to 2.39:1). Jedi Knight and Mysteries of the Sith each have their own
// pictures. Only the game's own art is covered: a background that a mod changed keeps its own
// picture. See jkGUIHd.c.
// Jedi Knight's HD pictures were provided by JKLE_Cougar, and its HD menu fonts are Shimstock's,
// based on JKLE_Cougar's; Mysteries of the Sith's pictures and fonts are Shimstock's, based on
// JKLE_Cougar's (credited in the box's hint, jkGUIDisplay.c). The same box turns the HD menu fonts
// on (jkGUIHdFont.h).

#define JKGUIHD_NUM_PICTURES (11)

// The box's state: the player's choice, kept with the game's settings (wuRegistry, "bHdMenus").
int jkGuiHd_IsEnabled(void);
void jkGuiHd_SetEnabled(int bEnabled);
// Whether the box is offered: in the browser build, in Jedi Knight or Mysteries of the Sith, with
// the page's pictures for that game.
int jkGuiHd_IsOffered(void);
// Whether the pictures are Mysteries of the Sith's (the page's mots-43 and mots-wide sets).
int jkGuiHd_IsMots(void);

// For the menu present (std3D_DrawMenu): which HD picture the 640x480 part of the menu buffer
// is showing the background of, or -1 (the box is off, it's not a menu the set covers, or the
// background isn't the game's own). *ppOrig is then that background's 640x480 8-bit pixels,
// a row every *pOrigPitch bytes, which the present compares pixel by pixel with the menu buffer
// (the menu's own drawing stays on top; where the menu buffer still shows the background, the
// picture shows instead). *pOrigGen (never 0) changes when those pixels might have.
int jkGuiHd_FindBackground(const uint8_t* pMenu, int menuPitch, int menuW, int menuH,
                           const uint8_t** ppOrig, int* pOrigPitch, uint32_t* pOrigGen);

// A picture's size in the game's 4:3 set or wide set, and the part of it under the 640x480 menu
// (x, y, w, h in its pixels: all of it for a 4:3 one). 0 for no such picture.
int jkGuiHd_GetPictureInfo(int picture, int bWide, int* pW, int* pH, float aPart[4]);
const char* jkGuiHd_GetName(int picture);

#endif // _JKGUIHD_H
