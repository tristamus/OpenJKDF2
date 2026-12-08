#include "jkGUIMain.h"

#include "General/stdBitmap.h"
#include "General/stdFont.h"
#include "Engine/rdMaterial.h" // TODO move tVBuffer
#include "stdPlatform.h"
#include "jk.h"
#include "Gui/jkGUIRend.h"
#include "Gui/jkGUI.h"
#include "World/jkPlayer.h"
#include "Main/jkStrings.h"
#include "General/stdFnames.h"
#include "General/Darray.h"
#include "Gui/jkGUITitle.h"
#include "Gui/jkGUISingleplayer.h"
#include "Gui/jkGUIMultiplayer.h"
#include "Gui/jkGUIDialog.h"
#include "Gui/jkGUIPlayer.h"
#include "Gui/jkGUISetup.h"
#include "Gui/jkGUIMods.h"
#include "Gui/jkGUILibrary.h"
#include "Win95/stdComm.h"
#include "Platform/wuRegistry.h"
#include "Win95/stdGdi.h"
#include "Win95/Windows.h"
#include "Main/Main.h"
#include "Main/jkMain.h"
#include "Main/jkRes.h"
#include "General/stdString.h"
#include "General/util.h"
#include "General/stdFnames.h"
#include "Main/sithCvar.h"
#include "stdPlatform.h"

// Added: the browser build is multiplayer-only, so its main menu hides Single Player,
// View Cutscenes and Expansions & Mods. Where the site serves the Mod Library,
// its button takes Expansions & Mods' place, in the row with Choose Player,
// Credits and Setup (jkGuiMain_LayOutRow).
#if defined(ARCH_WASM)
#define JKGUIMAIN_HIDE_SINGLEPLAYER
#define JKGUIMAIN_HIDE_CUTSCENES_AND_MODS
#ifdef PLATFORM_WSRELAY
#define JKGUIMAIN_MOD_LIBRARY
#endif
#endif

// Added
extern int jkCredits_cdOverride;
static char16_t jkGuiMain_versionBuffer[64];

static int jkGuiMain_bIdk = 1;
static int jkGuiMain_bKeepPlayerOnRestart = 0;
static int jkGuiCutscenes_initted;

static int32_t jkGuiMain_listboxIdk[2] = {0xd, 0xe};

static jkGuiElement jkGuiMain_cutscenesElements[5] = {
    {ELEMENT_TEXT, 0, 5, "GUI_VIEWCUTSCENES", 3, {0, 50, 640, 60}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_LISTBOX, 1, 2, 0, 0, {160, 135, 320, 240}, 1, 0, 0, 0, 0, jkGuiMain_listboxIdk, {0}, 0},
    {ELEMENT_TEXTBUTTON, 1, 2, "GUI_OK", 3, {340, 400, 140, 40}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_TEXTBUTTON, -1, 2, "GUI_CANCEL", 3, {150, 400, 180, 40}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_END, 0, 0, 0, 0, {0}, 0, 0, 0, 0, 0, 0, {0}, 0}
};

static jkGuiMenu jkGuiMain_cutscenesMenu = {jkGuiMain_cutscenesElements, -1, 0xFFFF, 0xFFFF, 0xF, 0, 0, jkGui_stdBitmaps, jkGui_stdFonts, 0, 0, "thermloop01.wav", "thrmlpu2.wav", 0, 0, 0, 0, 0, 0};

static jkGuiElement jkGuiMain_elements[11] = {
#ifndef TARGET_NO_MULTIPLAYER_MENUS
    {ELEMENT_TEXTBUTTON, 10, 5, "GUI_SINGLEPLAYER", 3, {0, 160, 640, 60}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_TEXTBUTTON, 11, 5, "GUI_MULTIPLAYER", 3, {0, 220, 640, 60}, 1, 0, 0, 0, 0, 0, {0}, 0},
#else
    {ELEMENT_TEXTBUTTON, 10, 5, "GUI_SINGLEPLAYER", 3, {0, 220, 640, 60}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_TEXT, 11, 5, NULL, 3, {0, 0, 0, 0}, 1, 0, 0, 0, 0, 0, {0}, 0},
#endif
    {ELEMENT_TEXTBUTTON, 12, 5, "GUI_QUIT", 3, {0, 280, 640, 60}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_TEXTBUTTON, 14, 2, "GUI_CHOOSEPLAYER", 3, {20, 380, 150, 40}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_TEXTBUTTON, 15, 2, "GUI_VIEWCUTSCENES", 3, {250, 380, 150, 40}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_TEXTBUTTON, 13, 2, "GUI_SETUP", 3, {470, 380, 150, 40}, 1, 0, 0, 0, 0, 0, {0}, 0},
#ifdef QOL_IMPROVEMENTS
    {ELEMENT_TEXTBUTTON, 16, 2, "GUI_CREDITS", 3, {130, 430, 150, 40}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_TEXTBUTTON, 17, 2, u"Expansions & Mods", 3, {370, 430, 150, 40}, 1, 0, 0, 0, 0, 0, {0}, 0},
    {ELEMENT_TEXT,  0,  0,  NULL,  3, {560, 440, 70, 15},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXT,  0,  0,  NULL,  3, {560, 455, 70, 15},  1,  0,  0,  0,  0,  0, {0},  0},
#else
    {ELEMENT_TEXTBUTTON, 16, 2, "GUI_CREDITS", 3, {250, 420, 150, 40}, 1, 0, 0, 0, 0, 0, {0}, 0},
#endif
    {ELEMENT_END, 0, 0, 0, 0, {0}, 0, 0, 0, 0, 0, 0, {0}, 0}
};

static jkGuiMenu jkGuiMain_menu = {jkGuiMain_elements, -1, 0xFFFF, 0xFFFF, 0xF, 0, 0, jkGui_stdBitmaps, jkGui_stdFonts, 0, 0, "thermloop01.wav", "thrmlpu2.wav", 0, 0, 0, 0, 0, 0};

#ifdef JKGUIMAIN_MOD_LIBRARY
// Added: whether the row under Multiplayer and Quit has the Mod Library.
static int jkGuiMain_bModLibrary = 0;

// The row under Multiplayer and Quit: Choose Player, Credits and Setup, evenly
// spaced and centered; with the Mod Library, Choose Player, Mod Library,
// Credits and Setup, four buttons across. Expansions & Mods' button is the
// Mod Library's.
static void jkGuiMain_LayOutRow(int bModLibrary)
{
    jkGuiElement* el = jkGuiMain_elements;
    int y = el[3].rect.y;

    jkGuiMain_bModLibrary = bModLibrary;
    el[7].wstr = u"Mod Library";
    el[7].bIsVisible = bModLibrary;
    el[7].rect.y = y;
    el[6].rect.y = y;
    if (bModLibrary)
    {
        // Choose Player, Mod Library, Credits, Setup
        el[3].rect.x = 10;
        el[7].rect.x = 165;
        el[6].rect.x = 320;
        el[5].rect.x = 475;
        el[3].rect.width = el[7].rect.width = el[6].rect.width = el[5].rect.width = 155;
    }
    else
    {
        el[3].rect.x = 20;
        el[6].rect.x = 245;
        el[5].rect.x = 470;
        el[3].rect.width = el[7].rect.width = el[6].rect.width = el[5].rect.width = 150;
    }
}

// The site's answer can come after the menu is up: the row changes then.
static void jkGuiMain_Idle(jkGuiMenu *pMenu)
{
    if (!jkGuiMain_bModLibrary && jkGuiLibrary_ModsAvailable())
    {
        jkGuiMain_LayOutRow(1);
        jkGuiRend_Paint(pMenu);
    }
}

// The Mod Library over the main menu, in the Host screen's colors. After
// Restart With It, the engine starts again with the mod: the menus return
// to the main loop, which exits, and main() starts it on the mod's folder,
// as Expansions & Mods does (jkGUIMods.c).
static void jkGuiMain_ShowModLibrary()
{
    char path[sizeof(openjkdf2_aRestartPath)];

    stdBitmap_EnsureData(jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]);
    jkGui_SetModeMenu(jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]->palette);
    if (jkGuiLibrary_ShowMods(Main_bMotsCompat, path, sizeof(path)))
    {
        stdPlatform_Printf("OpenJKDF2: Restarting with mod path \"%s\" from the Mod Library\n", path);
        stdString_SafeStrCopy(openjkdf2_aRestartPath, path, sizeof(openjkdf2_aRestartPath));
        openjkdf2_restartMode = OPENJKDF2_RESTART_PATH;
        g_should_exit = 1;
        return;
    }
    stdBitmap_EnsureData(jkGui_stdBitmaps[JKGUI_BM_BK_MAIN]);
    jkGui_SetModeMenu(jkGui_stdBitmaps[JKGUI_BM_BK_MAIN]->palette);
}
#endif

#if defined(PLATFORM_WSRELAY) && !defined(TARGET_NO_MULTIPLAYER_MENUS)
// Added: joining from a link (stdComm_WSRelay_StraightStep), the player this
// browser picked last (the registry's playerShortName, which the Players
// screen has selected): 1 once their settings are loaded, as Ok there does.
static int jkGuiMain_StraightPlayer()
{
    char name[32];
    char16_t wName[32];
    stdString_WcharToChar(name, jkPlayer_playerShortName, 31);
    name[31] = 0;
    wuRegistry_GetStr("playerShortName", name, 32, name);
    if ( !name[0] )
        return 0;
    stdString_CharToWchar(wName, name, 31);
    wName[31] = 0;
    int ok = jkPlayer_ReadConf(wName);
    stdPlatform_Printf("OpenJKDF2: Joining from a link as the player %s: %s.\n", name, ok ? "loaded" : "not loaded, the Players screen asks");
    return ok;
}

#endif
// The Players screen the game opens with. Added: not when joining from a
// link and the player picked last can be taken (jkGuiMain_StraightPlayer).
static void jkGuiMain_StartupPlayers()
{
#if defined(PLATFORM_WSRELAY) && !defined(TARGET_NO_MULTIPLAYER_MENUS)
    if ( stdComm_WSRelay_StraightPending(STDCOMM_WSRELAY_STRAIGHT_MAIN) && jkGuiMain_StraightPlayer() )
        return;
#endif
    jkGuiPlayer_ShowNewPlayer(1);
}

// MOTS altered
void jkGuiMain_Show()
{
    int v1; // esi

#ifdef JKGUI_SMOL_SCREEN
    for (int i = 0; i < 11; i++) {
        jkGuiMain_elements[i].rect = jkGuiMain_elements[i].rectOrig;
        jkGuiMain_elements[i].bIsSmolDirty = 1; 
    }
#endif

    if (!Main_bMotsCompat) {
        jkGuiMain_elements[0].rect.y = 160;
        jkGuiMain_elements[1].rect.y = 220;
        jkGuiMain_elements[2].rect.y = 280;
        jkGuiMain_elements[3].rect.y = 380;
        jkGuiMain_elements[4].rect.y = 380;
        jkGuiMain_elements[5].rect.y = 380;
#ifdef QOL_IMPROVEMENTS
        jkGuiMain_elements[6].rect.y = 430;
        jkGuiMain_elements[7].rect.y = 430;
#else
        jkGuiMain_elements[6].rect.y = 420;
#endif
    }
    else {
        jkGuiMain_elements[0].rect.y = 160+25;
        jkGuiMain_elements[1].rect.y = 220+25;
        jkGuiMain_elements[2].rect.y = 280+25;
        jkGuiMain_elements[3].rect.y = 380+5;
        jkGuiMain_elements[4].rect.y = 380+5;
        jkGuiMain_elements[5].rect.y = 380+5;
#ifdef QOL_IMPROVEMENTS
        jkGuiMain_elements[6].rect.y = 430;
        jkGuiMain_elements[7].rect.y = 430;
#else
        jkGuiMain_elements[6].rect.y = 420+5;
#endif
    }

#ifdef JKGUIMAIN_HIDE_SINGLEPLAYER
    // Added: a hidden element can't be drawn, clicked, focused or hotkeyed, so the
    // Single Player handler below stays in place but is unreachable. Multiplayer
    // and Quit move up half a slot so the pair stays centered where the three were.
    jkGuiMain_elements[0].bIsVisible = 0;
    jkGuiMain_elements[1].rect.y -= 30;
    jkGuiMain_elements[2].rect.y -= 30;
#endif

#ifdef JKGUIMAIN_HIDE_CUTSCENES_AND_MODS
    // Added: Expansions & Mods is hidden the same way (View Cutscenes further down,
    // where its visibility is set). Credits moves into the View Cutscenes slot, so
    // Choose Player, Credits and Setup share one evenly spaced, centered row.
    jkGuiMain_elements[7].bIsVisible = 0;
    jkGuiMain_elements[6].rect.x = 245;
    jkGuiMain_elements[6].rect.y = jkGuiMain_elements[3].rect.y;
#ifdef JKGUIMAIN_MOD_LIBRARY
    jkGuiMain_LayOutRow(jkGuiLibrary_ModsAvailable());
    jkGuiMain_menu.idkFunc = jkGuiMain_Idle;
#endif
#endif

#ifdef JKGUI_SMOL_SCREEN
    for (int i = 0; i < 11; i++) {
        jkGuiMain_elements[i].rect.y -= 60;
    }
    
    jkGuiMain_elements[0].rect.y += 70; // Singleplayer
    jkGuiMain_elements[7].rect.height += 15; // Expansions & Mods
    jkGuiMain_elements[8].rect.height += 10; // Version
    jkGuiMain_elements[9].rect.height += 10; // git hash
    jkGuiMain_elements[8].rect.y += 20;
    jkGuiMain_elements[9].rect.y += 40; // git hash
    jkGuiMain_elements[9].rect.x -= 15;
    jkGui_SmolScreenFixup(&jkGuiMain_menu, 0);
#endif

    // Added: OpenJKDF2 version
    jkGuiMain_elements[8].wstr = openjkdf2_waReleaseVersion;
    jkGuiMain_elements[9].wstr = openjkdf2_waReleaseCommitShort;

    // Added
    stdBitmap_EnsureData(jkGui_stdBitmaps[JKGUI_BM_BK_MAIN]);

    jkGui_SetModeMenu(jkGui_stdBitmaps[JKGUI_BM_BK_MAIN]->palette);
    if ( !jkGuiMain_bIdk && !jkPlayer_bHasLoadedSettingsOnce )
    {
        if ( !jkPlayer_playerShortName[0] || !jkPlayer_ReadConf(jkPlayer_playerShortName) )
            jkGuiPlayer_ShowNewPlayer(1);
    }
    // The Players screen, as the game starts (jkGuiMain_StartupPlayers).
    if ( !jkGuiMain_bIdk || (jkGuiMain_bIdk = 0, jkGuiMain_StartupPlayers(), !stdComm_dword_8321F8)
#ifndef TARGET_NO_MULTIPLAYER_MENUS 
        || jkGuiMultiplayer_Show2() != 1 
#endif
        )
    {
        if (Main_bMotsCompat) {
            jkGuiMain_elements[4].bIsVisible = Main_bDevMode; // MOTS added
        }
        else {
            jkGuiMain_elements[4].bIsVisible = 1;
        }
#ifdef JKGUIMAIN_HIDE_CUTSCENES_AND_MODS
        jkGuiMain_elements[4].bIsVisible = 0; // Added: View Cutscenes, see above
#endif

        do
        {
            if (g_should_exit) return; // Added

            jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMain_menu, &jkGuiMain_elements[2]);
#if defined(PLATFORM_WSRELAY) && !defined(TARGET_NO_MULTIPLAYER_MENUS)
            // Added: joining from a link, Multiplayer without the main menu
            // (stdComm_WSRelay_StraightStep).
            if ( stdComm_WSRelay_StraightStep(STDCOMM_WSRELAY_STRAIGHT_MAIN) )
                v1 = 11;
            else
#endif
            v1 = jkGuiRend_DisplayAndReturnClicked(&jkGuiMain_menu);
            switch ( v1 )
            {
                case 10:
                    v1 = jkGuiSingleplayer_Show();
                    break;
#ifndef TARGET_NO_MULTIPLAYER_MENUS
                case 11:
                    v1 = jkGuiMultiplayer_Show();
                    break;
#endif
                case 12:
                    // Added: moved to jkGuiMain_ConfirmQuit, which the Players
                    // screens shown at startup use too
                    if ( !jkGuiMain_ConfirmQuit() )
                        goto LABEL_12;
#ifndef WIN32_BLOBS
                    return;
#endif
                    break;
                case 13:
                    jkGuiSetup_Show();
                    v1 = -1;
                    break;
                case 14:
                    jkGuiPlayer_ShowNewPlayer(0);
LABEL_12:
                    v1 = -1;
                    break;
                case 15:
                    jkMain_SwitchTo12();
                    break;
                case 16:
                    jkCredits_cdOverride = 1; // Added: Simulate disk 1 in menu for jkCredits
                    jkMain_SwitchTo13();
                    break;
#ifdef QOL_IMPROVEMENTS
                case 17:
#ifdef JKGUIMAIN_MOD_LIBRARY
                    jkGuiMain_ShowModLibrary(); // Added
#else
                    jkGuiMods_Show();
#endif
                    v1 = -1;
                    break;
#endif
                default:
                    break;
            }
        }
        while ( v1 == -1 );
    }
    jkGui_SetModeGame();
}

// Added: Quit's question, and what Yes does. Shared by the main menu and the
// Players screens shown at startup (jkGUIPlayer.c). Returns 1 on Yes.
int jkGuiMain_ConfirmQuit()
{
    char16_t *v2; // eax
    char16_t *v4; // [esp-4h] [ebp-Ch]

    v4 = jkStrings_GetUniStringWithFallback("GUI_QUITCONFIRM_Q");
    v2 = jkStrings_GetUniStringWithFallback("GUI_QUITCONFIRM");
    if ( !jkGuiDialog_YesNoDialog(v2, v4) )
        return 0;

    // TODO proper shutdown?
#ifdef WIN32_BLOBS
    jk_PostMessageA(stdGdi_GetHwnd(), 16, 0, 0);
#else
    sithCvar_SaveGlobals();
    if ( jkPlayer_bHasLoadedSettingsOnce && jkPlayer_playerShortName[0] )
        jkPlayer_WriteConf(jkPlayer_playerShortName); // Added
    g_should_exit = 1;
    //exit(0);
#ifdef ARCH_WASM
    // Added: the page takes the player back to the lobby, instead of main()
    // starting the game again.
    openjkdf2_bQuitToLobby = 1;
#endif
#endif
    return 1;
}

void jkGuiMain_ShowCutscenes()
{
    char *v0; // ebx
    char *v1; // ebp
    char *v2; // edx
    char16_t *v3; // eax
    int v4; // eax
    const char *v5; // eax
    const char *v6; // eax
    int v7; // esi
    void *i; // eax
    int v9; // [esp+10h] [ebp-15Ch]
    Darray darray; // [esp+14h] [ebp-158h] BYREF
    char16_t v11[64]; // [esp+2Ch] [ebp-140h] BYREF // Added: was char -- %s in this codebase's tiny-printf reads a wide char16_t*, so a narrow buffer here produced garbage
    char v12[256]; // [esp+6Ch] [ebp-100h] BYREF

    if ( !jkGuiCutscenes_initted )
        jkGui_InitMenu(&jkGuiMain_cutscenesMenu, jkGui_stdBitmaps[JKGUI_BM_BK_SETUP]);
    jkGuiCutscenes_initted = 1;

    // Added
    stdBitmap_EnsureData(jkGui_stdBitmaps[JKGUI_BM_BK_MAIN]);
    
    jkGui_SetModeMenu(jkGui_stdBitmaps[JKGUI_BM_BK_MAIN]->palette);
    jkGuiRend_DarrayNewStr(&darray, 32, 1);
    if ( !jkPlayer_ReadConf(jkPlayer_playerShortName) )
    {
        stdString_SafeWStrCopy(v11, jkPlayer_playerShortName, 32); // Added: keep wide -- %s wants char16_t*
        Windows_ErrorMsgboxWide("ERR_CANNOT_SET_PLAYER %s", v11);
    }
    
    jkGuiMain_PopulateCutscenes(&darray, &jkGuiMain_cutscenesElements[1]);
    do
    {
        while ( 1 )
        {
            jkGuiRend_MenuSetReturnKeyShortcutElement(&jkGuiMain_cutscenesMenu, &jkGuiMain_cutscenesElements[2]);
            jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMain_cutscenesMenu, &jkGuiMain_cutscenesElements[3]);
            v4 = jkGuiRend_DisplayAndReturnClicked(&jkGuiMain_cutscenesMenu);
            if ( v4 != 1 )
                break;

            // Added: Moved these up
            v5 = (const char *)jkGuiRend_GetId(&darray, jkGuiMain_cutscenesElements[1].selectedTextEntry);
            snprintf(v12, 256, "video%c%s", '\\', v5); // Added: sprintf -> snprintf
            if ( util_FileExists(v12) || jkRes_LoadCD(jkPlayer_aCutsceneVal[jkGuiMain_cutscenesElements[1].selectedTextEntry]) ) // Added: Don't need a CD switch if it exists.
            {
                // Added: move up
                //v5 = (const char *)jkGuiRend_GetId(&darray, jkGuiMain_cutscenesElements[1].selectedTextEntry);
                //snprintf(v12, 256, "video%c%s", '\\', v5); // Added: sprintf -> snprintf
                if ( util_FileExists(v12) )
                {
                    jkMain_SwitchTo4(v12);
                    goto LABEL_17;
                }
                v6 = (const char *)jkGuiRend_GetId(&darray, jkGuiMain_cutscenesElements[1].selectedTextEntry);
                stdPrintf(pHS->errorPrint, ".\\Gui\\jkGUIMain.c", 297, "Cannot find cutscene '%s'.\n", v6);
            }
        }
    }
    while ( v4 != -1 );
    jkMain_MenuReturn();
LABEL_17:
    v7 = 0;
    for ( i = (void *)jkGuiRend_GetId(&darray, 0); i; i = (void *)jkGuiRend_GetId(&darray, v7) )
    {
        JK_FREE(i);
        ++v7;
    }
    jkGui_SetModeGame();
}

void jkGuiMain_Startup()
{
    stdPlatform_Printf("OpenJKDF2: %s\n", __func__); // Added
    
    jkGui_InitMenu(&jkGuiMain_menu, jkGui_stdBitmaps[JKGUI_BM_BK_MAIN]);

    // Added: clean reset (preserve active player across OPENJKDF2_RESTART_PATH)
    jkGuiMain_bIdk = !jkGuiMain_bKeepPlayerOnRestart;
    jkGuiMain_bKeepPlayerOnRestart = 0;
}

void jkGuiMain_Shutdown()
{
    stdPlatform_Printf("OpenJKDF2: %s\n", __func__); // Added

    // Added: clean reset
    jkGuiCutscenes_initted = 0;
    if ( openjkdf2_restartMode == OPENJKDF2_RESTART_PATH )
    {
        jkGuiMain_bKeepPlayerOnRestart = 1;
        jkGuiMain_bIdk = 0;
    }
    else
    {
        jkGuiMain_bKeepPlayerOnRestart = 0;
        jkGuiMain_bIdk = 1;
    }
}

void jkGuiMain_PopulateCutscenes(Darray *list, jkGuiElement *element)
{
    char* v2;
    char *v3; // ebx
    char16_t *v5; // eax
    int v6; // [esp+4h] [ebp-44h]
    char key[64]; // [esp+8h] [ebp-40h] BYREF

    v2 = jkPlayer_cutscenePath;
    for (v6 = 0; v6 < jkPlayer_setNumCutscenes; v6++)
    {
        v3 = _strcpy((char *)JK_ALLOC(_strlen(v2) + 1), v2);
        stdFnames_CopyShortName(key, 64, v3); // TODO aaaaaaa ??? disassembly was wrong?
        jkGuiTitle_sub_4189A0(key);
        v5 = jkStrings_GetUniString(key);
        jkGuiRend_DarrayReallocStr(list, v5, (intptr_t)v3);
        v2 += 32;
    }
    jkGuiRend_AddStringEntry(list, 0, 0);
    jkGuiRend_SetClickableString(element, list);
    element->selectedTextEntry = 0;
}

void jkGuiMain_FreeCutscenes(Darray *a1)
{
    int v1; // esi
    void *i; // eax

    v1 = 0;
    for ( i = (void *)jkGuiRend_GetId(a1, 0); i; i = (void *)jkGuiRend_GetId(a1, v1) )
    {
        JK_FREE(i);
        ++v1;
    }
}
