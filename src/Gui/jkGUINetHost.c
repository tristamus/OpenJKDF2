#include "World/jkTdir.h"
#include "jkGUINetHost.h"

#include <errno.h>

#include "General/stdBitmap.h"
#include "General/stdFont.h"
#include "Engine/rdMaterial.h" // TODO move tVBuffer
#include "Dss/sithMulti.h"
#include "stdPlatform.h"
#include "jk.h"
#include "Gui/jkGUIRend.h"
#include "Gui/jkGUI.h"
#include "Gui/jkGUIDialog.h"
#include "Gui/jkGUIMultiplayer.h"
#include "Main/jkStrings.h"
#include "Main/jkMain.h"
#include "Win95/stdComm.h"
#include "Platform/wuRegistry.h"
#include "General/stdString.h"
#include "Main/jkRes.h"
#include "Main/jkEpisode.h"
#include "Gui/jkGUISingleplayer.h"

#ifdef PLATFORM_WSRELAY
#include "Gui/jkGUILibrary.h"
#include "Gui/jkGUIPlaylist.h"
#include "Main/jkPlaylist.h"
#include "Platform/Networking/Imperial/stdComm_Imperial.h"
#include "Gameplay/sithDuel.h"
#include "Gameplay/jkRoleplay.h"
#endif

enum jkGuiNetHostButton_t
{
    GUI_OK = 1,
    GUI_CANCEL = -1,

    GUI_ADVANCED = 200,
#ifdef PLATFORM_WSRELAY
    GUI_LIBRARY = 201, // Added: Level Library... (jkGuiNetHost_OpenLibrary)
    GUI_PLAYLIST = 202, // Added: Playlist... (jkGuiNetHost_OpenPlaylist)
    GUI_STAY = 203, // Added: Ok that couldn't host: the screen stays up
#endif
};

enum jkGuiNetHostElement_t
{
    NETHOST_GAMENAME_TEXTBOX = 3,
    NETHOST_MAXPLAYERS_TEXTBOX = 5,
    NETHOST_SCORELIMIT_CHECKBOX = 6,
    NETHOST_SCORELIMIT_TEXTBOX = 7,
    NETHOST_TIMELIMIT_CHECKBOX = 8,
    NETHOST_TIMELIMIT_TEXTBOX = 9,
    NETHOST_TEAMMODE_CHECKBOX = 10,
    NETHOST_SINGLELEVEL_CHECKBOX = 11,
    NETHOST_STARS_TEXT = 13,
    NETHOST_STARS_LEFT_BUTTON = 14,
    NETHOST_STARS_RIGHT_BUTTON = 15,
    NETHOST_PASSWORD_TEXTBOX = 17,
    NETHOST_EPISODE_LISTBOX = 19,
    NETHOST_LEVEL_TEXT = 20,
    NETHOST_LEVEL_LISTBOX = 21,
    NETHOST_OK_BUTTON = 23,
    NETHOST_CANCEL_BUTTON = 24,

    NETHOST_PORT_TEXTBOX = 26,

    // MOTS added: only in jkGuiNetHost_aElementsMots
#ifdef QOL_IMPROVEMENTS
    NETHOST_PERSONALITIES_CHECKBOX = 27,
    NETHOST_JEDIONLY_CHECKBOX = 28,
#else
    NETHOST_PERSONALITIES_CHECKBOX = 25,
    NETHOST_JEDIONLY_CHECKBOX = 26,
#endif

#ifdef PLATFORM_WSRELAY
    // Added: the hit rules (stdComm_WSRelayHits.c), after MotS's checkboxes in
    // both lists.
    NETHOST_HITRULES_TEXT = NETHOST_JEDIONLY_CHECKBOX + 1,
    NETHOST_CLASSICHITS_CHECKBOX = NETHOST_JEDIONLY_CHECKBOX + 2,
    NETHOST_HWYSHITS_CHECKBOX = NETHOST_JEDIONLY_CHECKBOX + 3,
    // Added: Level Library..., on the Choose Episode line, last in both lists.
    NETHOST_LIBRARY_BUTTON = NETHOST_JEDIONLY_CHECKBOX + 4,
    // Added: Playlist..., on the Choose Level line, and what Single-level
    // only's place says while the playlist is picked, after it.
    NETHOST_PLAYLIST_BUTTON = NETHOST_JEDIONLY_CHECKBOX + 5,
    NETHOST_PLAYLIST_NOTE = NETHOST_JEDIONLY_CHECKBOX + 6,
#endif
};

enum jkGuiNetHostAdvancedElement_t
{
    NETHOST_TICKRATE_TEXTBOX = 3,
#ifdef QOL_IMPROVEMENTS
    NETHOST_DEDICATED_CHECKBOX = 4,
    NETHOST_COOP_CHECKBOX = 5,
    NETHOST_ADVANCED_ADDED = 6,
#else
    NETHOST_ADVANCED_ADDED = 4,
#endif
#ifdef PLATFORM_WSRELAY
    // Added: how far back a hit can reach, with Hit what you see
    // (stdComm_WSRelayHits.c).
    NETHOST_HITREACH_TEXTBOX = NETHOST_ADVANCED_ADDED + 1,
    // Added: Private duels, off by default (Gameplay/sithDuel.c).
    NETHOST_PRIVATE_DUELS_CHECKBOX = NETHOST_ADVANCED_ADDED + 2,
    // Added: Roleplay animations & actions (PR #169), off by default
    // (Gameplay/jkRoleplay.c).
    NETHOST_ROLEPLAY_CHECKBOX = NETHOST_ADVANCED_ADDED + 3,
    NETHOST_ADVANCED_OK_BUTTON = NETHOST_ADVANCED_ADDED + 4,
#else
    NETHOST_ADVANCED_OK_BUTTON = NETHOST_ADVANCED_ADDED,
#endif
    NETHOST_ADVANCED_CANCEL_BUTTON = NETHOST_ADVANCED_OK_BUTTON + 1,
};

static int32_t jkGuiNetHost_aIdk[2] = {0xd, 0xe};

#ifdef PLATFORM_WSRELAY
static int jkGuiNetHost_HitRulesClicked(jkGuiElement *pElement, jkGuiMenu *pMenu, int32_t mouseX, int32_t mouseY, int redraw);

// Added: the host's playlist (Main/jkPlaylist.c), the first row of Choose
// Episode when it has levels. The row's id is this, not an episode.
static char jkGuiNetHost_playlistRowId[4] = "";
static int jkGuiNetHost_bPlaylistRow = 0;
#endif

// MOTS altered
static jkGuiElement jkGuiNetHost_aElements[] =
{
    { ELEMENT_TEXT,         0, 0, NULL, 3, { 0, 410, 640, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 6, "GUI_MULTIPLAYER", 3, { 20, 20, 600, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, "GUI_GAMENAME", 2, { 20, 80, 270, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 16, { 20, 125, 270, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, "GUI_MAXPLAYERS", 2, { 20, 155, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 2, { 225, 160, 65, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUI_SCORELIMIT", 0, { 20, 190, 200, 40 }, 1, 0, "GUI_SCORELIMIT_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 3, { 225, 195, 65, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUI_TIMELIMIT", 0, { 20, 225, 200, 40 }, 1, 0, "GUI_TIMELIMIT_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 3, { 225, 230, 65, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUI_TEAMMODE", 0, { 20, 260, 200, 40 }, 1, 0, "GUI_TEAMMODE_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUI_SINGLELEVEL", 0, { 20, 295, 200, 40 }, 1, 0, "GUI_SINGLELEVEL_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, "GUI_MAXSTARS", 2, { 310, 80, 150, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, NULL, 2, { 375, 120, 120, 30 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_PICBUTTON,    1, 0, NULL, 33, { 310, 120, 30, 30 }, 1, 0, NULL, NULL, &jkGuiNetHost_sub_411AE0, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_PICBUTTON,    2, 0, NULL, 34, { 340, 120, 30, 30 }, 1, 0, NULL, NULL, &jkGuiNetHost_sub_411AE0, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, "GUINET_PASSWORD", 2, { 20, 340, 270, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 16, { 20, 380, 270, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#ifdef PLATFORM_WSRELAY
    // Added: ends before Level Library..., which is after it on its line: the
    // mouse finds the first element under it, and this one took the button's
    // left half.
    { ELEMENT_TEXT,         0, 0, "GUI_CHOOSEEPISODE", 2, { 310, 150, 145, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#else
    { ELEMENT_TEXT,         0, 0, "GUI_CHOOSEEPISODE", 2, { 310, 150, 240, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
#ifdef PLATFORM_WSRELAY
    // Added: the lists are a row shorter each, for the hit rules under them.
    { ELEMENT_LISTBOX,      0, 0, NULL, 0, { 310, 175, 320, 66 }, 1, 0, NULL, NULL, NULL, jkGuiNetHost_aIdk, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    // Added: ends before Playlist..., as Choose Episode ends before Level
    // Library...
    { ELEMENT_TEXT,         0, 0, "GUI_CHOOSELEVEL", 2, { 310, 246, 145, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_LISTBOX,      1, 0, NULL, 0, { 310, 270, 320, 96 }, 1, 0, NULL, NULL, NULL, jkGuiNetHost_aIdk, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#else
    { ELEMENT_LISTBOX,      0, 0, NULL, 0, { 310, 175, 320, 80 }, 1, 0, NULL, NULL, NULL, jkGuiNetHost_aIdk, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, "GUI_CHOOSELEVEL", 2, { 310, 265, 260, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_LISTBOX,      1, 0, NULL, 0, { 310, 290, 320, 110 }, 1, 0, NULL, NULL, NULL, jkGuiNetHost_aIdk, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
    { ELEMENT_TEXTBUTTON,   GUI_ADVANCED, 2, "GUI_ADVANCED", 3, { 220, 430, 200, 40 }, 1, 0, "GUI_ADVANCED_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBUTTON,   GUI_OK,  2, "GUI_OK", 3, { 420, 430, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBUTTON,   GUI_CANCEL, 2, "GUI_CANCEL", 3, { 20, 430, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#ifdef QOL_IMPROVEMENTS
    { ELEMENT_TEXT, 0, 0, "GUIEXT_SERVER_PORT", 2, { 540, 80, 90, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX, 0, 0, NULL, 16, { 540, 125, 90, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    
#endif
#ifdef PLATFORM_WSRELAY
    // Added: MotS's game type checkboxes' places, so the hit rules have the
    // same places in both lists.
    { ELEMENT_TEXT,         0, 0, NULL, 2, { 0, 0, 0, 0 }, 0, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, NULL, 2, { 0, 0, 0, 0 }, 0, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
#ifdef PLATFORM_WSRELAY
    // Added: the hit rules, a pair like MotS's game types, above Ok.
    { ELEMENT_TEXT,         0, 0, "GUIEXT_HIT_RULES", 2, { 310, 374, 70, 22 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUIEXT_CLASSIC_HITS", 0, { 382, 374, 76, 22 }, 1, 0, "GUIEXT_CLASSIC_HITS_HINT", NULL, &jkGuiNetHost_HitRulesClicked, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUIEXT_HWYS_HITS", 0, { 462, 374, 168, 22 }, 1, 0, "GUIEXT_HWYS_HITS_HINT", NULL, &jkGuiNetHost_HitRulesClicked, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    // Added: Level Library..., at the right end of the Choose Episode line, in
    // the gold button font of Ok, Cancel and Advanced (players missed it in
    // the small font of the labels). Its text ends at 630, the right edge of
    // the Episode list and the Server Port box. 4 higher than the label: drawn
    // at 150, its baseline was 4 below "Choose Episode:"'s in the game, and in
    // MotS its "y" cut into the Episode box's top line.
    { ELEMENT_TEXTBUTTON,   GUI_LIBRARY, 2, "GUIEXT_LEVEL_LIBRARY", 3, { 460, 146, 170, 20 }, 1, 0, "GUIEXT_LEVEL_LIBRARY_HINT", jkGuiNetHost_RightButtonDraw, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    // Added: Playlist..., the same way at the right end of the Choose Level
    // line (4 higher than its label, as Level Library...), and in Single-level
    // only's place, what the playlist does instead.
    { ELEMENT_TEXTBUTTON,   GUI_PLAYLIST, 2, "GUIEXT_PLAYLIST", 3, { 460, 242, 170, 20 }, 1, 0, "GUIEXT_PLAYLIST_HINT", jkGuiNetHost_RightButtonDraw, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, u"Next level: from the playlist", 2, { 20, 295, 270, 40 }, 0, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
    { ELEMENT_END, 0, 0, NULL, 0, { 0, 0, 0, 0 }, 0, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 }
};

static jkGuiMenu jkGuiNetHost_menu =
{
    jkGuiNetHost_aElements, 0, 65535, 65535, 15, NULL, NULL, jkGui_stdBitmaps, jkGui_stdFonts, 0, NULL, "thermloop01.wav", "thrmlpu2.wav", NULL, NULL, NULL, 0, NULL, NULL
};

// MOTS added: MotS's host screen, with its positions. MotS adds the game type checkboxes
// (personalities or ranked Jedi only) and drops the GUI_MAXSTARS label. The elements keep
// the order of the list above so the same indices work for both, with the checkboxes last.
static jkGuiElement jkGuiNetHost_aElementsMots[] =
{
    { ELEMENT_TEXT,         0, 0, NULL, 3, { 0, 410, 640, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 6, "GUI_MULTIPLAYER", 3, { 20, 15, 600, 50 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, "GUI_GAMENAME", 2, { 20, 90, 270, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 16, { 20, 115, 270, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, "GUI_MAXPLAYERS", 2, { 20, 145, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 2, { 225, 150, 65, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUI_SCORELIMIT", 0, { 20, 180, 200, 40 }, 1, 0, "GUI_SCORELIMIT_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 3, { 225, 185, 65, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUI_TIMELIMIT", 0, { 20, 215, 200, 40 }, 1, 0, "GUI_TIMELIMIT_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 3, { 225, 220, 65, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUI_TEAMMODE", 0, { 20, 250, 200, 40 }, 1, 0, "GUI_TEAMMODE_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUI_SINGLELEVEL", 0, { 20, 285, 200, 40 }, 1, 0, "GUI_SINGLELEVEL_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, NULL, 2, { 0, 0, 0, 0 }, 0, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 }, // GUI_MAXSTARS in JK
    { ELEMENT_TEXT,         0, 0, NULL, 2, { 400, 130, 120, 30 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_PICBUTTON,    1, 0, NULL, 33, { 335, 130, 30, 30 }, 1, 0, NULL, NULL, &jkGuiNetHost_sub_411AE0, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_PICBUTTON,    2, 0, NULL, 34, { 365, 130, 30, 30 }, 1, 0, NULL, NULL, &jkGuiNetHost_sub_411AE0, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, "GUINET_PASSWORD", 2, { 20, 360, 270, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX,      0, 0, NULL, 16, { 20, 380, 270, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#ifdef PLATFORM_WSRELAY
    // Added: ends before Level Library..., which is after it on its line: the
    // mouse finds the first element under it, and this one took the button's
    // left half.
    { ELEMENT_TEXT,         0, 0, "GUI_CHOOSEEPISODE", 2, { 310, 173, 145, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#else
    { ELEMENT_TEXT,         0, 0, "GUI_CHOOSEEPISODE", 2, { 310, 173, 240, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
#ifdef PLATFORM_WSRELAY
    // Added: the lists are a row shorter each, for the hit rules under them.
    { ELEMENT_LISTBOX,      0, 0, NULL, 0, { 310, 195, 320, 51 }, 1, 0, NULL, NULL, NULL, jkGuiNetHost_aIdk, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    // Added: ends before Playlist..., as in JK's list.
    { ELEMENT_TEXT,         0, 0, "GUI_CHOOSELEVEL", 2, { 310, 250, 145, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_LISTBOX,      1, 0, NULL, 0, { 310, 272, 320, 96 }, 1, 0, NULL, NULL, NULL, jkGuiNetHost_aIdk, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#else
    { ELEMENT_LISTBOX,      0, 0, NULL, 0, { 310, 195, 320, 75 }, 1, 0, NULL, NULL, NULL, jkGuiNetHost_aIdk, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, "GUI_CHOOSELEVEL", 2, { 310, 268, 260, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_LISTBOX,      1, 0, NULL, 0, { 310, 290, 320, 110 }, 1, 0, NULL, NULL, NULL, jkGuiNetHost_aIdk, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
    { ELEMENT_TEXTBUTTON,   GUI_ADVANCED, 2, "GUI_ADVANCED", 3, { 220, 430, 200, 40 }, 1, 0, "GUI_ADVANCED_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBUTTON,   GUI_OK,  2, "GUI_OK", 3, { 420, 430, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBUTTON,   GUI_CANCEL, 2, "GUI_CANCEL", 3, { 20, 430, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#ifdef QOL_IMPROVEMENTS
    // The checkboxes take JK's Server Port spot, so it moves under Single-level only
    { ELEMENT_TEXT, 0, 0, "GUIEXT_SERVER_PORT", 2, { 20, 320, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX, 0, 0, NULL, 16, { 225, 325, 65, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
    { ELEMENT_CHECKBOX,     0, 0, "GUI_TYPEPERSONALITIES", 0, { 310, 88, 330, 20 }, 1, 0, "GUI_PERSONALITIES_HINT", NULL, &jkGuiNetHost_PersonalitiesClicked, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUI_TYPEJEDIONLY", 0, { 310, 108, 330, 20 }, 1, 0, "GUI_JEDIONLY_HINT", NULL, &jkGuiNetHost_JediOnlyClicked, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#ifdef PLATFORM_WSRELAY
    // Added: the hit rules, a pair like MotS's game types, above Ok.
    { ELEMENT_TEXT,         0, 0, "GUIEXT_HIT_RULES", 2, { 310, 374, 70, 22 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUIEXT_CLASSIC_HITS", 0, { 382, 374, 76, 22 }, 1, 0, "GUIEXT_CLASSIC_HITS_HINT", NULL, &jkGuiNetHost_HitRulesClicked, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX,     0, 0, "GUIEXT_HWYS_HITS", 0, { 462, 374, 168, 22 }, 1, 0, "GUIEXT_HWYS_HITS_HINT", NULL, &jkGuiNetHost_HitRulesClicked, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    // Added: Level Library..., as in JK's list (4 higher, as there).
    { ELEMENT_TEXTBUTTON,   GUI_LIBRARY, 2, "GUIEXT_LEVEL_LIBRARY", 3, { 460, 169, 170, 20 }, 1, 0, "GUIEXT_LEVEL_LIBRARY_HINT", jkGuiNetHost_RightButtonDraw, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    // Added: Playlist... and the note in Single-level only's place, as in
    // JK's list (5 above its label: at 4, its baseline was 1 below
    // "Choose Level:"'s in MotS's font).
    { ELEMENT_TEXTBUTTON,   GUI_PLAYLIST, 2, "GUIEXT_PLAYLIST", 3, { 460, 245, 170, 20 }, 1, 0, "GUIEXT_PLAYLIST_HINT", jkGuiNetHost_RightButtonDraw, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT,         0, 0, u"Next level: from the playlist", 2, { 20, 285, 270, 40 }, 0, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
    { ELEMENT_END, 0, 0, NULL, 0, { 0, 0, 0, 0 }, 0, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 }
};

static jkGuiMenu jkGuiNetHost_menuMots =
{
    jkGuiNetHost_aElementsMots, 0, 65535, 65535, 15, NULL, NULL, jkGui_stdBitmaps, jkGui_stdFonts, 0, NULL, "thermloop01.wav", "thrmlpu2.wav", NULL, NULL, NULL, 0, NULL, NULL
};

// MOTS added: the host screen in use
static jkGuiElement* jkGuiNetHost_pElements = jkGuiNetHost_aElements;
static jkGuiMenu* jkGuiNetHost_pMenu = &jkGuiNetHost_menu;

static jkGuiElement jkGuiNetHost_aSettingsElements[] =
{
    { ELEMENT_TEXT, 0, 0, NULL, 3, { 0, 410, 640, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT, 0, 6, "GUI_MULTIPLAYER", 3, { 20, 20, 600, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXT, 0, 0, "GUI_TICKRATE", 2, { 70, 200, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX, 0, 0, NULL, 0, { 280, 210, 50, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#ifdef QOL_IMPROVEMENTS
    { ELEMENT_CHECKBOX, 0, 0, "GUIEXT_DEDICATED_SERVER", 0, { 70, 240, 200, 40 }, 1, 0, "GUIEXT_DEDICATED_SERVER_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX, 0, 0, "GUIEXT_COOP", 0, { 70, 270, 200, 40 }, 1, 0, "GUIEXT_COOP_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
#ifdef PLATFORM_WSRELAY
    { ELEMENT_TEXT, 0, 0, "GUIEXT_HIT_REACH", 2, { 70, 300, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBOX, 0, 0, NULL, 0, { 280, 310, 50, 20 }, 1, 0, "GUIEXT_HIT_REACH_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX, 0, 0, "GUIEXT_PRIVATE_DUELS", 0, { 70, 330, 200, 40 }, 1, 0, "GUIEXT_PRIVATE_DUELS_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_CHECKBOX, 0, 0, "GUIEXT_ROLEPLAY", 0, { 70, 360, 300, 40 }, 1, 0, "GUIEXT_ROLEPLAY_HINT", NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
    { ELEMENT_TEXTBUTTON, GUI_OK, 2, "GUI_OK", 3, { 420, 430, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_TEXTBUTTON, GUI_CANCEL, 2, "GUI_CANCEL", 3, { 20, 430, 200, 40 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
    { ELEMENT_END, 0, 0, NULL, 0, { 0, 0, 0, 0 }, 0, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 }
};

static jkGuiMenu jkGuiNetHost_menuSettings =
{
    jkGuiNetHost_aSettingsElements, 0, 65535, 65535, 15, NULL, NULL, jkGui_stdBitmaps, jkGui_stdFonts, 0, NULL, "thermloop01.wav", "thrmlpu2.wav", NULL, NULL, NULL, 0, NULL, NULL
};

static int jkGuiNetHost_bInitted;
static char16_t jkGuiNetHost_wstrStarsText[32];
static Darray jkGuiNetHost_dArray1;
static Darray jkGuiNetHost_dArray2;

// Added
char16_t jkGuiNetHost_portText[32];
int jkGuiNetHost_portNum = 27020;
int jkGuiNetHost_bIsDedicated = 0;
int jkGuiNetHost_bIsCoop = 0;
int jkGuiNetHost_bIsEpisodeCoop = 0;

int wstr_to_int_clamped(char16_t *pWstr, int minVal, int maxVal)
{
    char16_t *dummy;
    int val = jk_wcstol(pWstr, &dummy, 10);
     if (val < minVal)
    {
        return minVal;
    }
    else if (val > maxVal)
    {
        return maxVal;
    }

    return val;
}

#ifdef PLATFORM_WSRELAY
// Added: the hit rules this game hosts by, on the host screen above Ok:
// Classic unless Hit what you see is picked. How far back a hit can reach
// is on the Advanced screen.
static char16_t jkGuiNetHost_hitReachText[32];

static void jkGuiNetHost_ShowHitRules()
{
    jkGuiNetHost_pElements[NETHOST_CLASSICHITS_CHECKBOX].selectedTextEntry = !!stdComm_WSRelay_bClassicHits;
    jkGuiNetHost_pElements[NETHOST_HWYSHITS_CHECKBOX].selectedTextEntry = !stdComm_WSRelay_bClassicHits;
}

static void jkGuiNetHost_TakeHitRules()
{
    stdComm_WSRelay_bClassicHits = !jkGuiNetHost_pElements[NETHOST_HWYSHITS_CHECKBOX].selectedTextEntry;
}

static int jkGuiNetHost_HitRulesClicked(jkGuiElement *pElement, jkGuiMenu *pMenu, int32_t mouseX, int32_t mouseY, int redraw)
{
    int bClassic = (pElement == &jkGuiNetHost_pElements[NETHOST_CLASSICHITS_CHECKBOX]);
    jkGuiNetHost_pElements[NETHOST_CLASSICHITS_CHECKBOX].selectedTextEntry = bClassic;
    jkGuiNetHost_pElements[NETHOST_HWYSHITS_CHECKBOX].selectedTextEntry = !bClassic;
    if (pMenu)
    {
        jkGuiRend_UpdateAndDrawClickable(pElement, pMenu, 1);
        jkGuiRend_Paint(pMenu);
    }
    return 0;
}

static void jkGuiNetHost_ShowHitReach()
{
    jk_snwprintf(jkGuiNetHost_hitReachText, 0x20u, u"%d", stdComm_WSRelay_ClampReach(stdComm_WSRelay_hitReachMs));
    jkGuiNetHost_aSettingsElements[NETHOST_HITREACH_TEXTBOX].wstr = jkGuiNetHost_hitReachText;
    jkGuiNetHost_aSettingsElements[NETHOST_HITREACH_TEXTBOX].selectedTextEntry = 8;
    // Private duels sits under Hit reach and, like it, takes effect on Ok.
    jkGuiNetHost_aSettingsElements[NETHOST_PRIVATE_DUELS_CHECKBOX].selectedTextEntry = !!sithDuel_bAllowDuels;
    jkGuiNetHost_aSettingsElements[NETHOST_ROLEPLAY_CHECKBOX].selectedTextEntry = !!jkRoleplay_bHostRoleplay;
}

static void jkGuiNetHost_TakeHitReach()
{
    stdComm_WSRelay_hitReachMs = wstr_to_int_clamped(jkGuiNetHost_hitReachText, STDCOMM_WSRELAY_REACH_MIN, STDCOMM_WSRELAY_REACH_MAX);
    sithDuel_bAllowDuels = !!jkGuiNetHost_aSettingsElements[NETHOST_PRIVATE_DUELS_CHECKBOX].selectedTextEntry;
    jkRoleplay_bHostRoleplay = !!jkGuiNetHost_aSettingsElements[NETHOST_ROLEPLAY_CHECKBOX].selectedTextEntry;
}

// Added: the Level Library (Gui/jkGUILibrary.c), which Level Library... on
// the Choose Episode line opens. A level the host takes there is saved in the
// browser and written into episode/ by the page, and the library gives back
// its episode's name, for Choose Episode to pick.
static void jkGuiNetHost_EnumEpisodes();

// Level Library..., a text button drawn as jkGuiRend_TextButtonDraw draws one
// (its font goes up by one with the mouse over it and by two while it's
// pressed: med0, med1, med2), but with its text right-aligned: it ends where
// the Episode list's box and the Server Port box end (the right edge of its
// rect), measured in the font it's drawn in, so it stays put when the mouse is
// over it. The Playlist screen draws its buttons on the right with it too, and
// its count of levels (a text, which the mouse doesn't light).
void jkGuiNetHost_RightButtonDraw(jkGuiElement *pElement, jkGuiMenu *pMenu, tVBuffer *pVbuf, BOOL redraw)
{
    int32_t font = pElement->textType;
    rdRect rect = pElement->rect;
    if (pMenu->lastMouseOverClickable == pElement)
        font += (pMenu->lastMouseDownClickable == pElement) ? 2 : 1;
    if (redraw)
        jkGuiRend_CopyVBuffer(pMenu, &pElement->rect);
    int flags = pElement->selectedTextEntry;
    if (pElement->wstr)
    {
        int w = stdFont_sub_4355F0(pMenu->fonts[font], pElement->wstr);
        if (w < rect.width)
        {
            // Drawn from the left at right - w, in a rect a little wider
            // than the text: one exactly as wide wraps it onto two lines.
            rect.x += rect.width - w;
            rect.width = w + 8;
            flags &= ~1;
        }
    }
    stdFont_Draw3(pVbuf, pMenu->fonts[font], rect.y, &rect, flags, pElement->wstr, 1);
}

static void jkGuiNetHost_OpenLibrary()
{
    char name[32];
    int bPlaylist = 0, bRemoved = 0;
    jkGuiElement* pList = &jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX];

    if (!jkGuiLibrary_Show(Main_bMotsCompat, name, sizeof(name)))
    {
        // Remove can have taken a level out of episode/: list the episodes
        // again, with the one that was picked (or the playlist) picked again
        // if it's still there.
        if (!jkGuiLibrary_Removed())
            return;
        bRemoved = 1;
        name[0] = 0;
        int picked = pList->selectedTextEntry;
        jkGuiStringEntry* pPicked = picked >= 0 && picked < (int)jkGuiNetHost_dArray1.total
                                    ? jkGuiRend_GetStringEntry(&jkGuiNetHost_dArray1, picked) : NULL;
        if (pPicked && pPicked->str && pPicked->c_str == jkGuiNetHost_playlistRowId)
            bPlaylist = 1;
        else if (pPicked && pPicked->str && pPicked->c_str)
            stdString_SafeStrCopy(name, pPicked->c_str, sizeof(name));
    }

    // The level is in episode/ now: list the episodes again, with it picked.
    jkGuiNetHost_EnumEpisodes();
    if (bRemoved)
        pList->selectedTextEntry = 0;
    for (int i = 0; i < (int)jkGuiNetHost_dArray1.total; i++)
    {
        jkGuiStringEntry* pEntry = jkGuiRend_GetStringEntry(&jkGuiNetHost_dArray1, i);
        if (!pEntry || !pEntry->str || !pEntry->c_str)
            continue;
        if (pEntry->c_str == jkGuiNetHost_playlistRowId ? bPlaylist
                                                         : !bPlaylist && name[0] && !__strnicmp(pEntry->c_str, name, 0x20u))
        {
            pList->selectedTextEntry = i;
            break;
        }
    }
    jkGuiNetHost_sub_4119D0(pList, jkGuiNetHost_pMenu, -1, -1, 0);
}
#endif

// Added: Make sure stuff actually gets into the registry
void jkGuiNetHost_SaveSettings()
{
#ifdef QOL_IMPROVEMENTS
    if (jkGuiNetHost_bIsDedicated) {
        jkGuiNetHost_maxPlayers -= 1;
    }
    if (jkGuiNetHost_bIsDedicated) {
        jkGuiNetHost_sessionFlags |= SESSIONFLAG_ISDEDICATED;
    }
    else {
        jkGuiNetHost_sessionFlags &= ~SESSIONFLAG_ISDEDICATED;
    }

    if (jkGuiNetHost_bIsEpisodeCoop) {
        jkGuiNetHost_gameFlags |= MULTIMODEFLAG_COOP;
    }
    else {
        jkGuiNetHost_gameFlags &= ~MULTIMODEFLAG_COOP;
    }

#endif
    wuRegistry_SaveInt("maxRank", jkGuiNetHost_maxRank);
    wuRegistry_SaveInt("sessionFlags", jkGuiNetHost_sessionFlags);
    wuRegistry_SaveInt("gameFlags", jkGuiNetHost_gameFlags);
    wuRegistry_SaveInt("timeLimit", jkGuiNetHost_timeLimit);
    wuRegistry_SaveInt("scoreLimit", jkGuiNetHost_scoreLimit);
    wuRegistry_SaveInt("maxPlayers", jkGuiNetHost_maxPlayers);
    wuRegistry_SaveInt("tickRate", jkGuiNetHost_tickRate);
#ifndef ARCH_WASM
    wuRegistry_SetWString("gameName", jkGuiNetHost_gameName);
#endif
#ifdef QOL_IMPROVEMENTS
    wuRegistry_SaveInt("portNum", jkGuiNetHost_portNum);
    wuRegistry_SaveBool("bIsDedicated", jkGuiNetHost_bIsDedicated);
    wuRegistry_SaveBool("bIsCoop", jkGuiNetHost_bIsCoop);
    wuRegistry_SaveBool("bIsEpisodeCoop", jkGuiNetHost_bIsEpisodeCoop);

    wuRegistry_SaveBool("bUseScoreLimit", jkGuiNetHost_gameFlags & MULTIMODEFLAG_SCORELIMIT);
    wuRegistry_SaveBool("bUseTimeLimit", jkGuiNetHost_gameFlags & MULTIMODEFLAG_TIMELIMIT);
    wuRegistry_SaveBool("bIsSingleLevel", jkGuiNetHost_gameFlags & MULTIMODEFLAG_SINGLE_LEVEL);
    wuRegistry_SaveBool("bIsTeams", jkGuiNetHost_gameFlags & MULTIMODEFLAG_TEAMS);
#endif
#ifdef PLATFORM_WSRELAY
    wuRegistry_SaveBool("bClassicHits", stdComm_WSRelay_bClassicHits);
    wuRegistry_SaveInt("hitReachMs", stdComm_WSRelay_hitReachMs);
    wuRegistry_SaveBool("bPrivateDuels", sithDuel_bAllowDuels);
    wuRegistry_SaveBool("bRoleplay", jkRoleplay_bHostRoleplay);
#endif
}

void jkGuiNetHost_LoadSettings()
{
    jkGuiNetHost_maxRank = wuRegistry_GetInt("maxRank", jkGuiNetHost_maxRank);
    jkGuiNetHost_sessionFlags = wuRegistry_GetInt("sessionFlags", jkGuiNetHost_sessionFlags);
    jkGuiNetHost_gameFlags = wuRegistry_GetInt("gameFlags", jkGuiNetHost_gameFlags);
    jkGuiNetHost_timeLimit = wuRegistry_GetInt("timeLimit", jkGuiNetHost_timeLimit);
    jkGuiNetHost_scoreLimit = wuRegistry_GetInt("scoreLimit", jkGuiNetHost_scoreLimit);
    jkGuiNetHost_maxPlayers = wuRegistry_GetInt("maxPlayers", jkGuiNetHost_maxPlayers);
    jkGuiNetHost_tickRate = wuRegistry_GetInt("tickRate", jkGuiNetHost_tickRate);

    // Added: the Host screen saves the tick rate every time it closes, so a
    // new default would never reach anyone who has opened it. A saved value
    // that is still the default this player was last given moves to the new
    // one, once; a value they chose themselves stays.
    int tickRateDefault = wuRegistry_GetInt("tickRateDefault", TICKRATE_ORIGINAL_DEFAULT);
    if (tickRateDefault != TICKRATE_DEFAULT)
    {
        if (jkGuiNetHost_tickRate == tickRateDefault)
            jkGuiNetHost_tickRate = TICKRATE_DEFAULT;
        wuRegistry_SaveInt("tickRate", jkGuiNetHost_tickRate);
        wuRegistry_SaveInt("tickRateDefault", TICKRATE_DEFAULT);
    }

    // Added: the same for the player limit, which is saved alongside it. The
    // saved value is the count the Host screen shows, without a dedicated
    // host's own slot.
    int maxPlayersDefault = wuRegistry_GetInt("maxPlayersDefault", MAXPLAYERS_ORIGINAL_DEFAULT);
    if (maxPlayersDefault != MAXPLAYERS_DEFAULT)
    {
        if (jkGuiNetHost_maxPlayers == maxPlayersDefault)
            jkGuiNetHost_maxPlayers = MAXPLAYERS_DEFAULT;
        wuRegistry_SaveInt("maxPlayers", jkGuiNetHost_maxPlayers);
        wuRegistry_SaveInt("maxPlayersDefault", MAXPLAYERS_DEFAULT);
    }

    // MOTS added:
    //if (jkGuiNetHost_maxRank > 8) {
    //    jkGuiNetHost_maxRank = 8;
    //}

    memset(jkGuiNetHost_gameName, 0, sizeof(jkGuiNetHost_gameName));
#ifndef ARCH_WASM
    wuRegistry_GetWString("gameName", jkGuiNetHost_gameName, 0x40u, jkGuiNetHost_gameName);
#endif

#ifdef QOL_IMPROVEMENTS
    jkGuiNetHost_portNum = wuRegistry_GetInt("portNum", jkGuiNetHost_portNum);
    jkGuiNetHost_bIsDedicated = wuRegistry_GetBool("bIsDedicated", jkGuiNetHost_bIsDedicated);

    if (jkGuiNetHost_bIsDedicated) {
        jkGuiNetHost_maxPlayers += 1;
        // Added: a dedicated host takes at most 31 with its own slot, as OK on
        // the Host screen clamps it. A saved 32 would otherwise make it 33, past
        // the 32 player slots.
        if (jkGuiNetHost_maxPlayers > 31)
            jkGuiNetHost_maxPlayers = 31;
    }

    if (jkGuiNetHost_bIsDedicated) {
        jkGuiNetHost_sessionFlags |= SESSIONFLAG_ISDEDICATED;
    }
    else {
        jkGuiNetHost_sessionFlags &= ~SESSIONFLAG_ISDEDICATED;
    }

    jkGuiNetHost_bIsCoop = wuRegistry_GetBool("bIsCoop", jkGuiNetHost_bIsCoop);
    jkGuiNetHost_bIsEpisodeCoop = wuRegistry_GetBool("bIsEpisodeCoop", jkGuiNetHost_bIsCoop);
    if (jkGuiNetHost_bIsEpisodeCoop) {
        jkGuiNetHost_gameFlags |= MULTIMODEFLAG_COOP;
    }
    else {
        jkGuiNetHost_gameFlags &= ~MULTIMODEFLAG_COOP;
    }

    if(wuRegistry_GetBool("bUseScoreLimit", jkGuiNetHost_gameFlags & MULTIMODEFLAG_SCORELIMIT)) {
        jkGuiNetHost_gameFlags |= MULTIMODEFLAG_SCORELIMIT;
    }
    else {
        jkGuiNetHost_gameFlags &= ~MULTIMODEFLAG_SCORELIMIT;
    }

    if(wuRegistry_GetBool("bUseTimeLimit", jkGuiNetHost_gameFlags & MULTIMODEFLAG_TIMELIMIT)) {
        jkGuiNetHost_gameFlags |= MULTIMODEFLAG_TIMELIMIT;
    }
    else {
        jkGuiNetHost_gameFlags &= ~MULTIMODEFLAG_TIMELIMIT;
    }

    if(wuRegistry_GetBool("bIsSingleLevel", jkGuiNetHost_gameFlags & MULTIMODEFLAG_SINGLE_LEVEL)) {
        jkGuiNetHost_gameFlags |= MULTIMODEFLAG_SINGLE_LEVEL;
    }
    else {
        jkGuiNetHost_gameFlags &= ~MULTIMODEFLAG_SINGLE_LEVEL;
    }

    if(wuRegistry_GetBool("bIsTeams", jkGuiNetHost_gameFlags & MULTIMODEFLAG_TEAMS)) {
        jkGuiNetHost_gameFlags |= MULTIMODEFLAG_TEAMS;
    }
    else {
        jkGuiNetHost_gameFlags &= ~MULTIMODEFLAG_TEAMS;
    }

#endif
#ifdef PLATFORM_WSRELAY
    stdComm_WSRelay_bClassicHits = !!wuRegistry_GetBool("bClassicHits", stdComm_WSRelay_bClassicHits);
    stdComm_WSRelay_hitReachMs = stdComm_WSRelay_ClampReach(wuRegistry_GetInt("hitReachMs", stdComm_WSRelay_hitReachMs));
    sithDuel_bAllowDuels = !!wuRegistry_GetBool("bPrivateDuels", 0);
    jkRoleplay_bHostRoleplay = !!wuRegistry_GetBool("bRoleplay", 0);
#endif
}

void jkGuiNetHost_Startup()
{
    stdPlatform_Printf("OpenJKDF2: %s\n", __func__); // Added
    
    jkGui_InitMenu(&jkGuiNetHost_menu, jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]);
    jkGui_InitMenu(&jkGuiNetHost_menuMots, jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]); // MOTS added
    jkGui_InitMenu(&jkGuiNetHost_menuSettings, jkGui_stdBitmaps[JKGUI_BM_BK_SETUP]);
    
    jkGuiNetHost_LoadSettings();
    jkGuiNetHost_bInitted = 1;
}

void jkGuiNetHost_Shutdown()
{
    stdPlatform_Printf("OpenJKDF2: %s\n", __func__); // Added

    jkGuiNetHost_SaveSettings();
    jkGuiNetHost_bInitted = 0;

    // Added: clean reset
    memset(jkGuiNetHost_wstrStarsText, 0, sizeof(jkGuiNetHost_wstrStarsText));
    memset(&jkGuiNetHost_dArray1, 0, sizeof(jkGuiNetHost_dArray1));
    memset(&jkGuiNetHost_dArray2, 0, sizeof(jkGuiNetHost_dArray2));

    memset(jkGuiNetHost_portText, 0, sizeof(jkGuiNetHost_portText));

    jkGuiNetHost_portNum = 27020;
    jkGuiNetHost_bIsDedicated = 0;
    jkGuiNetHost_bIsCoop = 0;
}

// MOTS added: the rank picker only applies to ranked Jedi games
static void jkGuiNetHost_SetRankVisible(int bVisible)
{
    jkGuiNetHost_aElementsMots[NETHOST_STARS_TEXT].bIsVisible = bVisible;
    jkGuiNetHost_aElementsMots[NETHOST_STARS_LEFT_BUTTON].bIsVisible = bVisible;
    jkGuiNetHost_aElementsMots[NETHOST_STARS_RIGHT_BUTTON].bIsVisible = bVisible;
}

// Added: the kinds of episode the Host screen lists.
static jkEpisodeTypeFlags_t jkGuiNetHost_EpisodeMask()
{
    jkEpisodeTypeFlags_t loadMask = (JK_EPISODE_DEATHMATCH | JK_EPISODE_4_UNK | JK_EPISODE_SPECIAL_CTF);
    if (Main_bMotsCompat)
        loadMask |= JKM_EPISODE_SABER; // Added: list MotS's saber-only episodes (Sith Lightsaber Training)
#ifdef QOL_IMPROVEMENTS
    if (jkGuiNetHost_bIsCoop)
        loadMask |= JK_EPISODE_SINGLEPLAYER;
#endif
    return loadMask;
}

#ifdef PLATFORM_WSRELAY
// Games on the Imperial Network Protocol have desktop players, whose games
// work the next level out by themselves. The free demo has one level.
static int jkGuiNetHost_PlaylistAllowed()
{
    return !stdComm_Imperial_bActive && !stdComm_WSRelay_IsDemo();
}

static int jkGuiNetHost_IsPlaylistRow(jkGuiElement* pList)
{
    return jkGuiNetHost_bPlaylistRow && pList->unistr && pList->selectedTextEntry == 0 &&
           pList->unistr[0].c_str == jkGuiNetHost_playlistRowId;
}
#endif

// Added: the episodes the Host screen lists, into Choose Episode. It was
// written out where the screen opens and after Advanced.
static void jkGuiNetHost_EnumEpisodes()
{
    jkEpisodeTypeFlags_t loadMask = jkGuiNetHost_EpisodeMask();
#ifdef PLATFORM_WSRELAY
    // Added: the playlist first, then the episodes as
    // jkGuiSingleplayer_EnumEpisodes lists them.
    jkGuiNetHost_bPlaylistRow = jkGuiNetHost_PlaylistAllowed() && jkPlaylist_list.count > 0;
    if (jkGuiNetHost_bPlaylistRow)
    {
        char16_t row[96];
        const char16_t* pLevels = jkPlaylist_list.count == 1 ? u"level" : u"levels";
        const char16_t* pLoops = jkPlaylist_list.bLoop ? u", loops" : u"";

        if (jkPlaylist_list.name[0])
            jk_snwprintf(row, 96, u"Playlist: %s (%d %s%s)", jkPlaylist_list.name, jkPlaylist_list.count, pLevels, pLoops);
        else
            jk_snwprintf(row, 96, u"Playlist (%d %s%s)", jkPlaylist_list.count, pLevels, pLoops);

        jkEpisode_LoadVerify();
        jkGuiRend_DarrayFreeEntry(&jkGuiNetHost_dArray1);
        jkGuiRend_DarrayReallocStr(&jkGuiNetHost_dArray1, row, (intptr_t)jkGuiNetHost_playlistRowId);
        for (int i = 0; i < jkEpisode_var2; i++)
        {
            if (jkEpisode_aEpisodes[i].type & loadMask)
                jkGuiRend_DarrayReallocStr(&jkGuiNetHost_dArray1, jkEpisode_aEpisodes[i].unistr, (intptr_t)&jkEpisode_aEpisodes[i]);
        }
        jkGuiRend_DarrayReallocStr(&jkGuiNetHost_dArray1, 0, (intptr_t)0);
        jkGuiRend_SetClickableString(&jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX], &jkGuiNetHost_dArray1);
        return;
    }
#endif
    jkGuiSingleplayer_EnumEpisodes(&jkGuiNetHost_dArray1, &jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX], 0, loadMask);
}

#ifdef PLATFORM_WSRELAY
// Added: with the playlist's row picked, Choose Level is "Start with:" and
// lists the playlist's levels, and Single-level only's place says the
// playlist picks the next level. Returns whether the row is picked.
static int jkGuiNetHost_ShowPlaylistPicked(jkGuiElement* pList, jkGuiMenu* pMenu, int bMouse)
{
    jkGuiElement* el = jkGuiNetHost_pElements;
    int bPicked = jkGuiNetHost_IsPlaylistRow(pList);
    int bWas = el[NETHOST_PLAYLIST_NOTE].bIsVisible;

    el[NETHOST_LEVEL_TEXT].wstr = bPicked ? u"Start with:" : jkStrings_GetUniStringWithFallback("GUI_CHOOSELEVEL");
    el[NETHOST_SINGLELEVEL_CHECKBOX].bIsVisible = !bPicked;
    el[NETHOST_PLAYLIST_NOTE].bIsVisible = bPicked;
    pList->wHintText = bPicked ? u"Single-level only is off while the playlist is picked." : NULL;
    // A checkbox that went away gives the focus to the list.
    if (pMenu && pMenu->focusedElement && !pMenu->focusedElement->bIsVisible)
        pMenu->focusedElement = pList;

    if (!bPicked)
    {
        if (bWas && bMouse && pMenu)
            jkGuiRend_Paint(pMenu);
        return 0;
    }

    // The playlist's levels, to start with any of them. The level list's
    // other entries keep their files in their ids (jkGuiSingleplayer_sub_41AA30).
    for (int i = 0; i < (int)jkGuiNetHost_dArray2.total; i++)
    {
        jkGuiStringEntry* pEntry = jkGuiRend_GetStringEntry(&jkGuiNetHost_dArray2, i);
        if (pEntry && pEntry->id)
        {
            JK_FREE((void*)pEntry->id);
            pEntry->id = 0;
        }
    }
    jkGuiRend_DarrayFreeEntry(&jkGuiNetHost_dArray2);
    for (int i = 0; i < jkPlaylist_list.count; i++)
    {
        char16_t row[JKPLAYLIST_TITLE_LEN + 16];
        jk_snwprintf(row, sizeof(row) / sizeof(char16_t), u"%d. %s", i + 1, jkPlaylist_list.entries[i].title);
        jkGuiRend_DarrayReallocStr(&jkGuiNetHost_dArray2, row, 0);
    }
    jkGuiRend_DarrayReallocStr(&jkGuiNetHost_dArray2, 0, 0);
    jkGuiRend_SetClickableString(&el[NETHOST_LEVEL_LISTBOX], &jkGuiNetHost_dArray2);
    el[NETHOST_LEVEL_LISTBOX].selectedTextEntry = 0;
    el[NETHOST_LEVEL_LISTBOX].texInfo.textScrollY = 0;

    // A playlist's levels are all co-op or none (jkPlaylist_CanMix), so its
    // first level's say which. Any saber-only level makes it a ranked Jedi
    // game, as a saber-only episode does.
    int type = jkPlaylist_list.entries[0].type;
#ifdef QOL_IMPROVEMENTS
    jkGuiNetHost_bIsEpisodeCoop = !!(type & JK_EPISODE_SINGLEPLAYER);
#endif
    if (Main_bMotsCompat)
    {
        if (jkPlaylist_HasSaber(&jkPlaylist_list))
        {
            jkGuiNetHost_aElementsMots[NETHOST_PERSONALITIES_CHECKBOX].bIsVisible = 0;
            jkGuiNetHost_aElementsMots[NETHOST_JEDIONLY_CHECKBOX].selectedTextEntry = 1;
            jkGuiNetHost_aElementsMots[NETHOST_PERSONALITIES_CHECKBOX].selectedTextEntry = 0;
            jkGuiNetHost_SetRankVisible(1);
        }
        else
        {
            jkGuiNetHost_aElementsMots[NETHOST_PERSONALITIES_CHECKBOX].bIsVisible = 1;
        }
    }
    if (bMouse && pMenu)
        jkGuiRend_Paint(pMenu);
    return 1;
}

// Added: Playlist...: the Playlist screen, then Choose Episode again, with
// the playlist picked after Save Playlist, or what was picked before.
static void jkGuiNetHost_OpenPlaylist()
{
    jkGuiElement* pList = &jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX];
    char name[32];
    int bWasPlaylist = jkGuiNetHost_IsPlaylistRow(pList);

    name[0] = 0;
    if (!bWasPlaylist && pList->unistr && pList->selectedTextEntry >= 0 &&
        pList->selectedTextEntry < (int)jkGuiNetHost_dArray1.total && pList->unistr[pList->selectedTextEntry].c_str)
        stdString_SafeStrCopy(name, pList->unistr[pList->selectedTextEntry].c_str, sizeof(name));

    int bUsed = jkGuiPlaylist_Show(Main_bMotsCompat, jkGuiNetHost_EpisodeMask());

    // The Playlist screen loaded other episodes, and may have saved levels
    // from the Level Library: the episodes again, and the picked one's levels.
    jkGuiNetHost_EnumEpisodes();
    pList->selectedTextEntry = jkGuiNetHost_bPlaylistRow ? 1 : 0;
    if (jkGuiNetHost_bPlaylistRow && (bUsed || bWasPlaylist))
    {
        pList->selectedTextEntry = 0;
    }
    else if (name[0])
    {
        for (int i = 0; i < (int)jkGuiNetHost_dArray1.total; i++)
        {
            jkGuiStringEntry* pEntry = jkGuiRend_GetStringEntry(&jkGuiNetHost_dArray1, i);
            if (pEntry && pEntry->str && pEntry->c_str && pEntry->c_str != jkGuiNetHost_playlistRowId &&
                !__strnicmp(pEntry->c_str, name, 0x20u))
            {
                pList->selectedTextEntry = i;
                break;
            }
        }
    }
    pList->texInfo.textScrollY = 0;
    jkGuiNetHost_pElements[NETHOST_LEVEL_LISTBOX].selectedTextEntry = 0;
    jkGuiNetHost_sub_4119D0(pList, jkGuiNetHost_pMenu, -1, -1, 0);
}
#endif

// MOTS altered
int jkGuiNetHost_Show(jkMultiEntry3 *pMultiEntry)
{
    char16_t *v3; // eax
    int v4; // ebp
    char16_t *i; // eax
    int v10; // eax
    __int64 v11; // rax
    int v12; // eax
    int v13; // eax
    int v14; // eax
    int v15; // eax
    int v23; // [esp+14h] [ebp-16Ch]
    char16_t *a2; // [esp+18h] [ebp-168h] BYREF
    char16_t v25[32]; // [esp+20h] [ebp-160h] BYREF
    char16_t v26[32]; // [esp+60h] [ebp-120h] BYREF
    char16_t v27[32]; // [esp+A0h] [ebp-E0h] BYREF
    char16_t a1[32]; // [esp+E0h] [ebp-A0h] BYREF
    char v29[32]; // [esp+120h] [ebp-60h] BYREF
    char16_t v30[32]; // [esp+140h] [ebp-40h] BYREF

    jkGuiNetHost_LoadSettings(); // Added
#ifdef PLATFORM_WSRELAY
    jkPlaylist_Load(Main_bMotsCompat); // Added: the playlist kept in this browser
#endif

    // MOTS added
    if (Main_bMotsCompat) {
        jkGuiNetHost_pElements = jkGuiNetHost_aElementsMots;
        jkGuiNetHost_pMenu = &jkGuiNetHost_menuMots;
    }
    else {
        jkGuiNetHost_pElements = jkGuiNetHost_aElements;
        jkGuiNetHost_pMenu = &jkGuiNetHost_menu;
    }

    stdString_SafeWStrCopy(v25, u"8", 0x20);
    stdString_SafeWStrCopy(v26, u"", 0x20);
    stdString_SafeWStrCopy(v27, u"", 0x20);
    jkGuiNetHost_pElements[NETHOST_SCORELIMIT_CHECKBOX].selectedTextEntry = jkGuiNetHost_gameFlags & MULTIMODEFLAG_SCORELIMIT;
    jkGuiNetHost_pElements[NETHOST_TIMELIMIT_CHECKBOX].selectedTextEntry = jkGuiNetHost_gameFlags & MULTIMODEFLAG_TIMELIMIT;
    jkGuiNetHost_pElements[NETHOST_SINGLELEVEL_CHECKBOX].selectedTextEntry = jkGuiNetHost_gameFlags & MULTIMODEFLAG_SINGLE_LEVEL;
    jkGuiNetHost_pElements[NETHOST_TEAMMODE_CHECKBOX].selectedTextEntry = jkGuiNetHost_gameFlags & MULTIMODEFLAG_TEAMS;
    // MOTS added: MULTIMODEFLAG_1000 is a ranked Jedi game, otherwise players pick personalities
    if (Main_bMotsCompat) {
        jkGuiNetHost_aElementsMots[NETHOST_PERSONALITIES_CHECKBOX].selectedTextEntry = !(jkGuiNetHost_gameFlags & MULTIMODEFLAG_1000);
        jkGuiNetHost_aElementsMots[NETHOST_JEDIONLY_CHECKBOX].selectedTextEntry = !!(jkGuiNetHost_gameFlags & MULTIMODEFLAG_1000);
        jkGuiNetHost_SetRankVisible(!!(jkGuiNetHost_gameFlags & MULTIMODEFLAG_1000));
    }
#ifdef PLATFORM_WSRELAY
    jkGuiNetHost_ShowHitRules();
#endif
    if ( !jkGuiNetHost_gameName[0] )
    {
        jk_snwprintf(jkGuiNetHost_gameName, 0x20u, jkStrings_GetUniStringWithFallback("GUI_DEFAULT_GAME_NAME"), jkPlayer_playerShortName);
    }
    jkGuiNetHost_pElements[NETHOST_GAMENAME_TEXTBOX].wstr = jkGuiNetHost_gameName;
    jkGuiNetHost_pElements[NETHOST_GAMENAME_TEXTBOX].selectedTextEntry = 16;
#ifdef QOL_IMPROVEMENTS
    jk_snwprintf(v25, 0x20u, u"%d", jkGuiNetHost_bIsDedicated ? jkGuiNetHost_maxPlayers-1 : jkGuiNetHost_maxPlayers);
#else
    jk_snwprintf(v25, 0x20u, u"%d", jkGuiNetHost_maxPlayers);
#endif
    jkGuiNetHost_pElements[NETHOST_MAXPLAYERS_TEXTBOX].wstr = v25;
    jkGuiNetHost_pElements[NETHOST_MAXPLAYERS_TEXTBOX].selectedTextEntry = 3;
    jk_snwprintf(v27, 0x20u, u"%d", jkGuiNetHost_scoreLimit);
    //a2[0] = (unsigned int)jkGuiNetHost_timeLimit; wat??
    jkGuiNetHost_pElements[NETHOST_SCORELIMIT_TEXTBOX].wstr = v27;
    jkGuiNetHost_pElements[NETHOST_SCORELIMIT_TEXTBOX].selectedTextEntry = 4;
#ifdef QOL_IMPROVEMENTS
    jk_snwprintf(jkGuiNetHost_portText, 0x20u, u"%d", jkGuiNetHost_portNum);
    jkGuiNetHost_pElements[NETHOST_PORT_TEXTBOX].wstr = jkGuiNetHost_portText;
    jkGuiNetHost_pElements[NETHOST_PORT_TEXTBOX].selectedTextEntry = 31;
#endif
    jk_snwprintf(v26, 0x20u, u"%d", (unsigned int)(__int64)((flex_d_t)(unsigned int)jkGuiNetHost_timeLimit * 0.000016666667));
    jkGuiNetHost_pElements[NETHOST_TIMELIMIT_TEXTBOX].wstr = v26;
    jkGuiNetHost_pElements[NETHOST_TIMELIMIT_TEXTBOX].selectedTextEntry = 4;
    __snprintf(v29, 32, "RANK_%d_L", jkGuiNetHost_maxRank); // sprintf -> snprintf
    jk_snwprintf(jkGuiNetHost_wstrStarsText, 0x80u, jkStrings_GetUniStringWithFallback("GUI_RANK"), jkGuiNetHost_maxRank, jkStrings_GetUniStringWithFallback(v29));
    memset(v30, 0, sizeof(v30));
    jkGuiNetHost_pElements[NETHOST_STARS_TEXT].wstr = jkGuiNetHost_wstrStarsText;
    if (!Main_bMotsCompat) {
        for (int i = NETHOST_STARS_TEXT - 1; i <= NETHOST_STARS_RIGHT_BUTTON; i++)
            jkGuiNetHost_pElements[i].bIsVisible = !jkTdir_active;
    }
    jkGuiNetHost_pElements[NETHOST_PASSWORD_TEXTBOX].wstr = v30;
    jkGuiNetHost_pElements[NETHOST_PASSWORD_TEXTBOX].selectedTextEntry = 16;
    jkGuiRend_DarrayNewStr(&jkGuiNetHost_dArray1, jkEpisode_var2 + 1, 1);

    jkGuiNetHost_EnumEpisodes();
    jkGuiRend_DarrayNewStr(&jkGuiNetHost_dArray2, 10, 1);
    jkGuiRend_DarrayReallocStr(&jkGuiNetHost_dArray2, 0, 0);
    jkGuiRend_SetClickableString(&jkGuiNetHost_pElements[NETHOST_LEVEL_LISTBOX], &jkGuiNetHost_dArray2);
    jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX].clickHandlerFunc = jkGuiNetHost_sub_4119D0;
    jkGui_sub_412E20(jkGuiNetHost_pMenu, 100, 101, 101);
    jkGuiRend_MenuSetReturnKeyShortcutElement(jkGuiNetHost_pMenu, &jkGuiNetHost_pElements[NETHOST_OK_BUTTON]);
    jkGuiRend_MenuSetEscapeKeyShortcutElement(jkGuiNetHost_pMenu, &jkGuiNetHost_pElements[NETHOST_CANCEL_BUTTON]);
    
    jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX].selectedTextEntry = 0;
#ifdef PLATFORM_WSRELAY
    // Added: the playlist is picked when it was hosted last, else the first
    // episode under it.
    if (jkGuiNetHost_bPlaylistRow && !wuRegistry_GetBool("serverPlaylist", 0))
        jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX].selectedTextEntry = 1;
    jkGuiNetHost_pElements[NETHOST_PLAYLIST_NOTE].bIsVisible = 0;
    jkGuiNetHost_pElements[NETHOST_SINGLELEVEL_CHECKBOX].bIsVisible = 1;
#endif
    jkGuiNetHost_sub_4119D0(&jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX], jkGuiNetHost_pMenu, -1, -1, 0);
#ifdef PLATFORM_WSRELAY
    jkGuiNetHost_pElements[NETHOST_LIBRARY_BUTTON].bIsVisible = jkGuiLibrary_IsAvailable();
    jkGuiNetHost_pElements[NETHOST_PLAYLIST_BUTTON].bIsVisible = jkGuiNetHost_PlaylistAllowed();
#endif

    do
    {
        v4 = jkGuiRend_DisplayAndReturnClicked(jkGuiNetHost_pMenu);
        if ( v4 == GUI_OK )
        {
#ifdef PLATFORM_WSRELAY
            // Added: with the playlist picked, the game starts with the level
            // picked under Start with:, from its own episode.
            int bPlaylist = jkGuiNetHost_IsPlaylistRow(&jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX]);
            int playlistStart = jkGuiNetHost_pElements[NETHOST_LEVEL_LISTBOX].selectedTextEntry;
            if (bPlaylist)
            {
                if (playlistStart < 0 || playlistStart >= jkPlaylist_list.count)
                    playlistStart = 0;
                jkPlaylistEntry* pStart = &jkPlaylist_list.entries[playlistStart];
                if (!jkGuiSingleplayer_FUN_0041d590(pStart->gob))
                {
                    char16_t text[256];
                    jk_snwprintf(text, 256, u"%s is in %S, which isn't in your game any more. Edit the playlist, or start with another level.",
                                 pStart->title, pStart->gob);
                    jkGuiDialog_ErrorDialog(jkStrings_GetUniStringWithFallback("GUINET_HOSTERROR"), text);
                    v4 = GUI_STAY;
                    continue;
                }
            }
#endif
            pMultiEntry->multiModeFlags = 0;
            stdString_SafeWStrCopy(pMultiEntry->serverName, jkGuiNetHost_gameName, 0x20);
            for ( i = __wcschr(pMultiEntry->serverName, ':'); i; i = __wcschr(pMultiEntry->serverName, ':') )
                *i = '-';
            
#ifdef PLATFORM_WSRELAY
            if (bPlaylist)
            {
                stdString_SafeStrCopy(pMultiEntry->episodeGobName, jkPlaylist_list.entries[playlistStart].gob, 0x20);
                stdString_SafeStrCopy(pMultiEntry->mapJklFname, jkPlaylist_list.entries[playlistStart].jkl, 0x80);
                // As picking an episode leaves it (jkGuiNetHost_sub_4119D0).
                jkRes_LoadGob(pMultiEntry->episodeGobName);
            }
            else
#endif
            {
            stdString_SafeStrCopy(pMultiEntry->episodeGobName, jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX].unistr[jkGuiNetHost_pElements[NETHOST_EPISODE_LISTBOX].selectedTextEntry].c_str, 0x20);
            stdString_SafeStrCopy(pMultiEntry->mapJklFname, jkGuiNetHost_pElements[NETHOST_LEVEL_LISTBOX].unistr[jkGuiNetHost_pElements[NETHOST_LEVEL_LISTBOX].selectedTextEntry].c_str + sizeof(int), 0x80); // Added: +sizeof(int)
            }
            
            v10 = wstr_to_int_clamped(v25, 1, 32);

            // Added: Clamping is slightly different for dedicated
            if (jkGuiNetHost_bIsDedicated) {
                v10 += 1;
                if (v10 < 2)
                    v10 = 2;
                if (v10 > 31)
                    v10 = 31;
            }

            pMultiEntry->maxPlayers = v10;
            jkGuiNetHost_maxPlayers = v10;
            pMultiEntry->maxRank = jkGuiNetHost_maxRank;
            v23 = wstr_to_int_clamped(v26, 1, 100);
            v11 = (__int64)((flex_d_t)v23 * 60000.0);
            pMultiEntry->timeLimit = v11;
            jkGuiNetHost_timeLimit = v11;
            if ( jkGuiNetHost_pElements[NETHOST_TIMELIMIT_CHECKBOX].selectedTextEntry )
            {
                pMultiEntry->multiModeFlags |= MULTIMODEFLAG_TIMELIMIT;
            }
            v13 = wstr_to_int_clamped(v27, 0, 999);
            pMultiEntry->scoreLimit = v13;
            jkGuiNetHost_scoreLimit = v13;
            if ( jkGuiNetHost_pElements[NETHOST_SCORELIMIT_CHECKBOX].selectedTextEntry )
            {
                pMultiEntry->multiModeFlags |= MULTIMODEFLAG_SCORELIMIT;
            }
            if ( jkGuiNetHost_pElements[NETHOST_SINGLELEVEL_CHECKBOX].selectedTextEntry )
            {
                pMultiEntry->multiModeFlags |= MULTIMODEFLAG_SINGLE_LEVEL;
            }
            if ( jkGuiNetHost_pElements[NETHOST_TEAMMODE_CHECKBOX].selectedTextEntry )
                pMultiEntry->multiModeFlags |= (MULTIMODEFLAG_100 | MULTIMODEFLAG_2 | MULTIMODEFLAG_TEAMS);
            // MOTS added: the game type. Episodes of type 0x10 are always ranked Jedi games.
            // Personality characters are all rank 7, so that's a personalities game's rank.
            if (Main_bMotsCompat) {
                pMultiEntry->multiModeFlags &= ~(MULTIMODEFLAG_1000 | MULTIMODEFLAG_2000);
                if (jkGuiSingleplayer_FUN_0041d590(pMultiEntry->episodeGobName) & 0x10)
                    pMultiEntry->multiModeFlags |= (MULTIMODEFLAG_1000 | MULTIMODEFLAG_2000);
                else if (jkGuiNetHost_aElementsMots[NETHOST_JEDIONLY_CHECKBOX].selectedTextEntry)
                    pMultiEntry->multiModeFlags |= MULTIMODEFLAG_1000;
                else
                    pMultiEntry->maxRank = 7;
            }
            stdString_SafeWStrCopy(pMultiEntry->wPassword, v30, 0x20);
            if (_wcslen(pMultiEntry->wPassword)) {
                jkGuiNetHost_sessionFlags |= SESSIONFLAG_PASSWORD; // Added: wtf?
            }
            pMultiEntry->tickRateMs = jkGuiNetHost_tickRate;
            pMultiEntry->sessionFlags = jkGuiNetHost_sessionFlags;
#ifdef PLATFORM_WSRELAY
            // Added: the Advanced screen's Roleplay box, for every game that joins.
            if (jkRoleplay_bHostRoleplay)
                pMultiEntry->multiModeFlags |= JKRP_MULTIMODEFLAG_ROLEPLAY;
#endif
            jkGuiNetHost_gameFlags = pMultiEntry->multiModeFlags;
#ifdef PLATFORM_WSRELAY
            jkGuiNetHost_TakeHitRules();
#endif
#ifdef QOL_IMPROVEMENTS
            jkGuiNetHost_portNum = wstr_to_int_clamped(jkGuiNetHost_portText, 1, 65535);
            wuRegistry_SetWString("serverPassword", pMultiEntry->wPassword);
            wuRegistry_SaveStr("serverEpisodeGob", pMultiEntry->episodeGobName);
            wuRegistry_SaveStr("serverMapJkl", pMultiEntry->mapJklFname);

            // Added: Only add Co-op flags on singleplayer levels
            if (jkGuiSingleplayer_FUN_0041d590(pMultiEntry->episodeGobName) & JK_EPISODE_SINGLEPLAYER) {
                jkGuiNetHost_bIsEpisodeCoop = 1;
            }
            else {
                jkGuiNetHost_bIsEpisodeCoop = 0;
            }

            if (jkGuiNetHost_bIsDedicated) {
                jkGuiNetHost_sessionFlags |= SESSIONFLAG_ISDEDICATED;
            }

            if (jkGuiNetHost_bIsEpisodeCoop) {
                jkGuiNetHost_gameFlags |= MULTIMODEFLAG_COOP;
            }
            else {
                jkGuiNetHost_gameFlags &= ~MULTIMODEFLAG_COOP;
            }
            pMultiEntry->multiModeFlags = jkGuiNetHost_gameFlags;
            pMultiEntry->sessionFlags = jkGuiNetHost_sessionFlags;
#endif
#ifdef PLATFORM_WSRELAY
            // Added: a playlist goes on to its next level whatever Single-level
            // only says (its tick is kept for next time).
            if (bPlaylist)
                pMultiEntry->multiModeFlags &= ~MULTIMODEFLAG_SINGLE_LEVEL;
            // A playlist with saber-only levels is a ranked Jedi game from its
            // first level, whichever that is: saber only goes on and off with
            // the level (jkPlaylist_LevelRules).
            if (bPlaylist && Main_bMotsCompat && jkPlaylist_HasSaber(&jkPlaylist_list))
                pMultiEntry->multiModeFlags |= MULTIMODEFLAG_1000;
            jkPlaylist_SetHosting(bPlaylist, playlistStart);
            wuRegistry_SaveBool("serverPlaylist", bPlaylist);
#endif
        }
        else if ( v4 == GUI_ADVANCED )
        {
            stdString_SafeWStrCopy(a1, u"", 0x20);
            jk_snwprintf(a1, 0x20u, u"%d", jkGuiNetHost_tickRate);
            jkGuiNetHost_aSettingsElements[NETHOST_TICKRATE_TEXTBOX].wstr = a1;
            jkGuiNetHost_aSettingsElements[NETHOST_TICKRATE_TEXTBOX].selectedTextEntry = 32;
#ifdef QOL_IMPROVEMENTS
            jkGuiNetHost_aSettingsElements[NETHOST_DEDICATED_CHECKBOX].selectedTextEntry = jkGuiNetHost_bIsDedicated;
            jkGuiNetHost_aSettingsElements[NETHOST_COOP_CHECKBOX].selectedTextEntry = jkGuiNetHost_bIsCoop;
#endif
#ifdef PLATFORM_WSRELAY
            jkGuiNetHost_ShowHitReach();
#endif
            // Fixed: Return and Escape are Ok and Cancel. They were the
            // checkboxes Added under them, so Return checked Dedicated Server.
            jkGuiRend_MenuSetReturnKeyShortcutElement(&jkGuiNetHost_menuSettings, &jkGuiNetHost_aSettingsElements[NETHOST_ADVANCED_OK_BUTTON]);
            jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiNetHost_menuSettings, &jkGuiNetHost_aSettingsElements[NETHOST_ADVANCED_CANCEL_BUTTON]);
            if ( jkGuiRend_DisplayAndReturnClicked(&jkGuiNetHost_menuSettings) == GUI_OK )
            {
                pMultiEntry->sessionFlags = 0;
                pMultiEntry->tickRateMs = wstr_to_int_clamped(a1, TICKRATE_MIN, TICKRATE_MAX);
                jkGuiNetHost_tickRate = pMultiEntry->tickRateMs;
                jkGuiNetHost_sessionFlags = pMultiEntry->sessionFlags;
#ifdef PLATFORM_WSRELAY
                jkGuiNetHost_TakeHitReach();
#endif
            }
#ifdef QOL_IMPROVEMENTS
            jkGuiNetHost_bIsDedicated = !!jkGuiNetHost_aSettingsElements[NETHOST_DEDICATED_CHECKBOX].selectedTextEntry;
            jkGuiNetHost_bIsCoop = !!jkGuiNetHost_aSettingsElements[NETHOST_COOP_CHECKBOX].selectedTextEntry;

            jkGuiNetHost_EnumEpisodes();
#endif
        }
#ifdef PLATFORM_WSRELAY
        else if ( v4 == GUI_LIBRARY )
        {
            jkGuiNetHost_OpenLibrary();
        }
        else if ( v4 == GUI_PLAYLIST )
        {
            jkGuiNetHost_OpenPlaylist();
        }
    }
    while ( v4 == GUI_ADVANCED || v4 == GUI_LIBRARY || v4 == GUI_PLAYLIST || v4 == GUI_STAY );
#else
    }
    while ( v4 == GUI_ADVANCED );
#endif

    jkGuiNetHost_SaveSettings(); // Added: Make sure stuff actually gets into the registry
    jkGuiRend_DarrayFree(&jkGuiNetHost_dArray1);
    jkGuiRend_DarrayFree(&jkGuiNetHost_dArray2);
    return v4;
}

int jkGuiNetHost_sub_4118C0(jkMultiEntry3 *pEntry)
{
    int v1; // edi
    int tickRate; // eax
    char16_t a1a[32]; // [esp+8h] [ebp-40h] BYREF

    a1a[0] = 0;
    memset(&a1a[1], 0, 0x3Cu);
    a1a[31] = 0;
    jk_snwprintf(a1a, 0x20u, u"%d", jkGuiNetHost_tickRate);
    jkGuiNetHost_aSettingsElements[NETHOST_TICKRATE_TEXTBOX].wstr = a1a;
    jkGuiNetHost_aSettingsElements[NETHOST_TICKRATE_TEXTBOX].selectedTextEntry = 32;
#ifdef PLATFORM_WSRELAY
    jkGuiNetHost_ShowHitReach();
#endif
    // Fixed: Ok and Cancel, as above.
    jkGuiRend_MenuSetReturnKeyShortcutElement(&jkGuiNetHost_menuSettings, &jkGuiNetHost_aSettingsElements[NETHOST_ADVANCED_OK_BUTTON]);
    jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiNetHost_menuSettings, &jkGuiNetHost_aSettingsElements[NETHOST_ADVANCED_CANCEL_BUTTON]);
    v1 = jkGuiRend_DisplayAndReturnClicked(&jkGuiNetHost_menuSettings);
    if ( v1 == GUI_OK )
    {
        pEntry->sessionFlags = 0;
        tickRate = wstr_to_int_clamped(a1a, TICKRATE_MIN, TICKRATE_MAX);
        pEntry->tickRateMs = tickRate;
        jkGuiNetHost_tickRate = tickRate;
        jkGuiNetHost_sessionFlags = pEntry->sessionFlags;
#ifdef PLATFORM_WSRELAY
        jkGuiNetHost_TakeHitReach();
#endif
    }
    return v1;
}

// MOTS altered
int jkGuiNetHost_sub_4119D0(jkGuiElement *pElement, jkGuiMenu *pMenu, int32_t mouseX, int32_t mouseY, int redraw)
{
    if ( mouseX != -1 || mouseY != -1 )
        jkGuiRend_ClickSound(pElement, pMenu, mouseX, mouseY, redraw);

#ifdef PLATFORM_WSRELAY
    // Added: the playlist's row lists the playlist's levels.
    if ( jkGuiNetHost_ShowPlaylistPicked(pElement, pMenu, mouseX != -1 || mouseY != -1) )
        return 0;
#endif

    jkRes_LoadGob(pElement->unistr[pElement->selectedTextEntry].c_str);

    if ( jkEpisode_Load(&jkGui_episodeLoad) )
    {
        jkGuiSingleplayer_sub_41AA30(
            &jkGuiNetHost_dArray2,
            &jkGuiNetHost_pElements[NETHOST_LEVEL_LISTBOX],
            0,
            jkRes_episodeGobName,
            jkGui_episodeLoad.type,
            jkGui_episodeLoad.numSeq,
            jkGui_episodeLoad.currentEpisodeEntryIdx,
            jkGui_episodeLoad.paEntries);
    }
    else
    {
        jkGuiRend_DarrayFreeEntry(&jkGuiNetHost_dArray2);
        jkGuiRend_DarrayReallocStr(&jkGuiNetHost_dArray2, jkStrings_GetUniStringWithFallback("GUI_NO_LEVELS_IN_EPISODE"), 0);
        jkGuiRend_DarrayReallocStr(&jkGuiNetHost_dArray2, 0, 0);
        jkGuiRend_SetClickableString(&jkGuiNetHost_pElements[NETHOST_LEVEL_LISTBOX], &jkGuiNetHost_dArray2);
    }

#ifdef QOL_IMPROVEMENTS
    // Added: Only add Co-op flags on singleplayer levels
    if (jkGuiSingleplayer_FUN_0041d590(pElement->unistr[pElement->selectedTextEntry].c_str) & JK_EPISODE_SINGLEPLAYER) {
        jkGuiNetHost_bIsEpisodeCoop = 1;
    }
    else {
        jkGuiNetHost_bIsEpisodeCoop = 0;
    }
#endif

    // MOTS added: episodes of type 0x10 can only be ranked Jedi games
    if (Main_bMotsCompat) {
        if (jkGuiSingleplayer_FUN_0041d590(pElement->unistr[pElement->selectedTextEntry].c_str) & 0x10) {
            jkGuiNetHost_aElementsMots[NETHOST_PERSONALITIES_CHECKBOX].bIsVisible = 0;
            jkGuiNetHost_aElementsMots[NETHOST_JEDIONLY_CHECKBOX].selectedTextEntry = 1;
            jkGuiNetHost_aElementsMots[NETHOST_PERSONALITIES_CHECKBOX].selectedTextEntry = 0;
            jkGuiNetHost_SetRankVisible(1);
        }
        else {
            jkGuiNetHost_aElementsMots[NETHOST_PERSONALITIES_CHECKBOX].bIsVisible = 1;
        }

        if ( mouseX != -1 || mouseY != -1 )
            jkGuiRend_Paint(pMenu);
        return 0;
    }

    if ( mouseX != -1 || mouseY != -1 )
        jkGuiRend_UpdateAndDrawClickable(&jkGuiNetHost_pElements[NETHOST_LEVEL_LISTBOX], jkGuiNetHost_pMenu, 1);
    return 0;
}

// MOTS added: the game type checkboxes work as a pair, and the rank picker only shows for ranked Jedi
int jkGuiNetHost_JediOnlyClicked(jkGuiElement *pElement, jkGuiMenu *pMenu, int32_t mouseX, int32_t mouseY, int redraw)
{
    jkGuiNetHost_aElementsMots[NETHOST_JEDIONLY_CHECKBOX].selectedTextEntry = 1;
    jkGuiNetHost_aElementsMots[NETHOST_PERSONALITIES_CHECKBOX].selectedTextEntry = 0;
    if (pMenu)
        jkGuiRend_UpdateAndDrawClickable(pElement, pMenu, 1);
    jkGuiNetHost_SetRankVisible(1);
    if (pMenu)
        jkGuiRend_Paint(pMenu);
    return 0;
}

int jkGuiNetHost_PersonalitiesClicked(jkGuiElement *pElement, jkGuiMenu *pMenu, int32_t mouseX, int32_t mouseY, int redraw)
{
    jkGuiNetHost_aElementsMots[NETHOST_JEDIONLY_CHECKBOX].selectedTextEntry = 0;
    jkGuiNetHost_aElementsMots[NETHOST_PERSONALITIES_CHECKBOX].selectedTextEntry = 1;
    if (pMenu)
        jkGuiRend_UpdateAndDrawClickable(pElement, pMenu, 1);
    jkGuiNetHost_SetRankVisible(0);
    if (pMenu)
        jkGuiRend_Paint(pMenu);
    return 0;
}

int jkGuiNetHost_sub_411AE0(jkGuiElement *pElement, jkGuiMenu *pMenu, int32_t mouseX, int32_t mouseY, int redraw)
{
    char16_t *v7; // eax
    int v9; // [esp-8h] [ebp-28h]
    char16_t *v11; // [esp-4h] [ebp-24h]
    char v12[32]; // [esp+0h] [ebp-20h] BYREF

    if ( pElement->hoverId == 1 )
    {
        if ( jkGuiNetHost_maxRank )
        {
            stdString_snprintf(v12, 32, "RANK_%d_L", --jkGuiNetHost_maxRank);
            v11 = jkStrings_GetUniStringWithFallback(v12);
            v9 = jkGuiNetHost_maxRank;
            v7 = jkStrings_GetUniStringWithFallback("GUI_RANK");
            jk_snwprintf(jkGuiNetHost_wstrStarsText, 0x80u, v7, v9, v11);
            jkGuiNetHost_pElements[NETHOST_STARS_TEXT].wstr = jkGuiNetHost_wstrStarsText;
            jkGuiRend_UpdateAndDrawClickable(&jkGuiNetHost_pElements[NETHOST_STARS_TEXT], pMenu, 1);
        }
    }
    else if ( pElement->hoverId == 2 && (unsigned int)jkGuiNetHost_maxRank < 8 )
    {
        stdString_snprintf(v12, 32, "RANK_%d_L", ++jkGuiNetHost_maxRank);
        jk_snwprintf(jkGuiNetHost_wstrStarsText, 0x80u, jkStrings_GetUniStringWithFallback("GUI_RANK"), jkGuiNetHost_maxRank, jkStrings_GetUniStringWithFallback(v12));
        jkGuiNetHost_pElements[NETHOST_STARS_TEXT].wstr = jkGuiNetHost_wstrStarsText;
        jkGuiRend_UpdateAndDrawClickable(&jkGuiNetHost_pElements[NETHOST_STARS_TEXT], pMenu, 1);
        return 0;
    }
    return 0;
}
