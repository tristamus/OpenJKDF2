#include "Gameplay/jkRoleplay.h"
#include "jkGUIMultiplayer.h"
#ifdef PLATFORM_WSRELAY
#include "Platform/Networking/Imperial/stdComm_Imperial.h" // Added: stdComm_Imperial_JoinErrorText
#endif

#include "General/stdBitmap.h"
#include "General/stdFont.h"
#include "Engine/rdMaterial.h" // TODO move tVBuffer
#include "Dss/sithMulti.h"
#include "stdPlatform.h"
#include "jk.h"
#include "Gui/jkGUIRend.h"
#include "Gui/jkGUI.h"
#include "Gui/jkGUIBuildMulti.h"
#include "Gui/jkGUINetHost.h"
#include "Gui/jkGUIDialog.h"
#include "Main/jkStrings.h"
#include "Main/jkMain.h"
#include "Win95/stdComm.h"
#include "Platform/wuRegistry.h"
#include "General/stdString.h"
#include "Devices/sithComm.h"

static int jkGuiMultiplayer_bInitted = 0;
static int32_t jkGuiMultiplayer_aElements2_aIdk[2] = {0xd, 0xe};
static int32_t jkGuiMultiplayer_aElements3_aIdk[2] = {0xd, 0xe};

static jkGuiElement jkGuiMultiplayer_aElements[6] = {
    {ELEMENT_TEXT,  0,  6, "GUI_MULTIPLAYER",  3, {0x4, 20, 0x258, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBUTTON, 0x64,  2, "GUI_JOINGAME",  3, {0x50, 0x50, 0xC8, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBUTTON, 0x65,  2, "GUI_STARTGAME",  3, {0x168, 0x50, 0xC8, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBUTTON, 0x66,  2, "GUI_MULTIPLAYER_CHARACTERS",  3, {170, 0x78, 300, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBUTTON, -1,  2, "GUI_CANCEL",  3, {20, 0x1AE, 0xC8, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_END,  0,  0,  0,  0, {0},  0,  0,  0,  0,  0,  0, {0},  0},
};

static jkGuiElement jkGuiMultiplayer_aElements2[7] = {
    {ELEMENT_TEXT,  0,  0,  0,  3, {0, 0x19A, 0x280, 20},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXT,  0,  6, "GUI_MULTIPLAYER",  3, {20, 20, 0x258, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXT,  0,  2, "GUI_CHOOSEAPROVIDER",  2, {170, 0x82, 0x1D6, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_LISTBOX,  1,  0,  0,  0, {100, 0xB4, 0x1B8, 0x6E},  1,  0, "GUI_PROVIDER_HINT",  0,  0, jkGuiMultiplayer_aElements2_aIdk, {0},  0},
    {ELEMENT_TEXTBUTTON,  1,  2, "GUI_OK",  3, {0x1A4, 0x1AE, 0xC8, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBUTTON, -1,  2, "GUI_CANCEL",  3, {20, 0x1AE, 0xC8, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_END,  0,  0,  0,  0, {0},  0,  0,  0,  0,  0,  0, {0},  0},
};

static jkGuiElement jkGuiMultiplayer_aElements3[13] = {
    {ELEMENT_TEXT,  0,  0,  0,  3, { 0, 0x19A, 0x280, 20},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXT,  0,  6, "GUI_MULTIPLAYER",  3, {20, 20, 0x258, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXT,  0,  0, "GUI_CHOOSEAGAME",  2, {170, 0x82, 0x1C2, 20},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_LISTBOX,  1,  0,  0,  0, {170, 0xA0, 320, 0x6E},  1,  0, "GUI_GAMESTOJOIN_HINT",  0, jkGuiMultiplayer_sub_413E00, jkGuiMultiplayer_aElements3_aIdk, {0},  0},
#ifdef QOL_IMPROVEMENTS
    {ELEMENT_TEXT,  0,  0, "GUINET_PASSWORD",  2, {170, 300+5, 100, 20},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBOX,  0,  0, jkGuiMultiplayer_stru_556168.field_300, 0x20, {280, 295+10, 210, 20},  1,  0,  0,  0,  0,  0, {0},  0},
#else
    {ELEMENT_TEXT,  0,  0, "GUINET_PASSWORD",  2, {170, 300, 100, 20},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBOX,  0,  0, jkGuiMultiplayer_stru_556168.field_300, 0x20, {280, 295, 210, 20},  1,  0,  0,  0,  0,  0, {0},  0},
#endif
    {ELEMENT_TEXT,  0,  1, jkGuiMultiplayer_stru_556168.field_0,  3, {0x32, 0x14A, 0x21C, 20},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXT,  0,  0, jkGuiMultiplayer_stru_556168.field_100,  3, {0x32, 0x163, 0x21C, 20},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXT,  0,  0, jkGuiMultiplayer_stru_556168.field_200,  3, {0x32, 0x17C, 0x21C, 20},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBUTTON,  1,  2, "GUI_OK",  3, {0x1A4, 0x1AE, 0xC8, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBUTTON, -1,  2, "GUI_CANCEL",  3, {20, 0x1AE, 0xC8, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
#ifdef QOL_IMPROVEMENTS
    { ELEMENT_TEXTBOX, 0, 0, NULL, 255, { 170, 280, 320, 20 }, 1, 0, NULL, NULL, NULL, NULL, { 0, 0, 0, 0, 0, { 0, 0, 0, 0 } }, 0 },
#endif
    {ELEMENT_END,  0,  0,  0,  0, {0},  0,  0,  0,  0,  0,  0, {0},  0},
};

static jkGuiElement jkGuiMultiplayer_aElements4[4] = {
    {ELEMENT_TEXT,  0,  6, "GUI_MULTIPLAYER",  3, {20, 20, 0x258, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXT,  0,  2, "GUI_SYNCHRONIZING",  3, { 0, 0xD2, 0x280, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_TEXTBUTTON, -1,  2, "GUI_CANCEL",  3, {20, 0x1AE, 0xC8, 0x28},  1,  0,  0,  0,  0,  0, {0},  0},
    {ELEMENT_END,  0,  0,  0,  0, {0},  0,  0,  0,  0,  0,  0, {0},  0},
};

static jkGuiMenu jkGuiMultiplayer_menu = {jkGuiMultiplayer_aElements, -1, 0xFFFF, 0xFFFF, 0xF, 0, 0, jkGui_stdBitmaps, jkGui_stdFonts, 0, 0, "thermloop01.wav", "thrmlpu2.wav", 0, 0, 0, 0, 0, 0};
static jkGuiMenu jkGuiMultiplayer_menu2 = {jkGuiMultiplayer_aElements2, 0, 0xFFFF, 0xFFFF, 0xF, 0, 0, jkGui_stdBitmaps, jkGui_stdFonts, 0, 0, "thermloop01.wav", "thrmlpu2.wav", 0, 0, 0, 0, 0, 0};
static jkGuiMenu jkGuiMultiplayer_menu3 = {jkGuiMultiplayer_aElements3, 0, 0xFFFF, 0xFFFF, 0xF, 0, 0, jkGui_stdBitmaps, jkGui_stdFonts, 0, jkGuiMultiplayer_sub_4140B0, "thermloop01.wav", "thrmlpu2.wav", 0, 0, 0, 0, 0, 0};
static jkGuiMenu jkGuiMultiplayer_menu4 = {jkGuiMultiplayer_aElements4, -1, 0xFFFF, 0xFFFF, 0xF, 0, 0, jkGui_stdBitmaps, jkGui_stdFonts, 0, jkGuiMultiplayer_idk, "thermloop01.wav", "thrmlpu2.wav", 0, 0, 0, 0, 0, 0};

char16_t jkGuiMultiplayer_ipText[256];

void jkGuiMultiplayer_Startup()
{
    stdPlatform_Printf("OpenJKDF2: %s\n", __func__); // Added
    
    jkGui_InitMenu(&jkGuiMultiplayer_menu, jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]);
    jkGui_InitMenu(&jkGuiMultiplayer_menu2, jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]);
    jkGui_InitMenu(&jkGuiMultiplayer_menu3, jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]);
    jkGui_InitMenu(&jkGuiMultiplayer_menu4, jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]);
    jkGuiMultiplayer_bInitted = 1;

#ifdef QOL_IMPROVEMENTS
    wuRegistry_GetWString("lastConnectedHost", jkGuiMultiplayer_ipText, 0x100, u"127.0.0.1");
    jkGuiMultiplayer_aElements3[11].wstr = jkGuiMultiplayer_ipText;
    jkGuiMultiplayer_aElements3[11].selectedTextEntry = 255;
#endif
}

void jkGuiMultiplayer_Shutdown()
{
    stdPlatform_Printf("OpenJKDF2: %s\n", __func__); // Added

    jkGuiMultiplayer_bInitted = 0;
}

// MOTS altered?
int jkGuiMultiplayer_Show()
{
    int result; // eax
    uint32_t v1; // esi
    sith_dplay_connection *v2; // edi
    int v3; // esi
    HRESULT v4; // eax
    char16_t *v5; // eax
    char16_t *v6; // eax
    int v7; // esi
    BOOL v8; // ecx
    HRESULT v10; // eax
    char16_t *v11; // eax
    int v12; // esi
    int v13; // eax
    uint32_t v14; // esi
    sith_dplay_connection *v15; // edi
    int v16; // esi
    HRESULT v17; // eax
    char16_t *v18; // eax
    char16_t *v19; // eax
    char16_t *v20; // eax
    int v21; // eax
    char16_t *v22; // eax
    char16_t *v23; // eax
    char16_t *v24; // [esp-4h] [ebp-268h]
    char16_t *v25; // [esp-4h] [ebp-268h]
    char16_t *v27; // [esp-4h] [ebp-268h]
    char16_t *v28; // [esp-4h] [ebp-268h]
    char16_t *v29; // [esp-4h] [ebp-268h]
    char16_t *v30; // [esp-4h] [ebp-268h]
    char16_t *v31; // [esp-4h] [ebp-268h]
    Darray array; // [esp+10h] [ebp-254h] BYREF
    Darray a1; // [esp+28h] [ebp-23Ch] BYREF
    jkMultiEntry3 v34; // [esp+40h] [ebp-224h] BYREF
    jkMultiEntry4 v35; // [esp+180h] [ebp-E4h] BYREF

LABEL_1:
    while ( 2 )
    {
        while ( 2 )
        {
            jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMultiplayer_menu, &jkGuiMultiplayer_aElements[4]);
#ifdef PLATFORM_WSRELAY
            // Added: joining from a link, Join Game without this menu
            // (stdComm_WSRelay_StraightStep).
            if ( stdComm_WSRelay_StraightStep(STDCOMM_WSRELAY_STRAIGHT_MULTI) )
                result = 100;
            else
#endif
            result = jkGuiRend_DisplayAndReturnClicked(&jkGuiMultiplayer_menu);
            switch ( result )
            {
                case -1:
                    return result;
                case 100:
                    jkGuiRend_DarrayNewStr(&a1, 4, 1);
                    jkGuiRend_DarrayFreeEntry(&a1);
                    v1 = 0;
                    if ( jkGuiMultiplayer_numConnections )
                    {
                        v2 = jkGuiMultiplayer_aConnections;
                        do
                        {
                            jkGuiRend_DarrayReallocStr(&a1, v2->name, 0);
                            ++v1;
                            ++v2;
                        }
                        while ( v1 < jkGuiMultiplayer_numConnections );
                    }
                    jkGuiRend_AddStringEntry(&a1, 0, 0);
                    jkGuiRend_SetClickableString(&jkGuiMultiplayer_aElements2[3], &a1);
                    jkGuiMultiplayer_aElements2[3].selectedTextEntry = 0;
#ifdef PLATFORM_WSRELAY
                    // Added: the landing page's Join picked an Imperial Network
                    // Protocol game: start on that connection (stdComm_Imperial.c).
                    if ( stdComm_Imperial_WantsJoin() )
                        jkGuiMultiplayer_aElements2[3].selectedTextEntry = STDCOMM_IMPERIAL_CONNECTION;
#endif
                    jkGuiRend_MenuSetReturnKeyShortcutElement(&jkGuiMultiplayer_menu2, &jkGuiMultiplayer_aElements2[4]);
                    jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMultiplayer_menu2, &jkGuiMultiplayer_aElements2[5]);
#ifdef PLATFORM_WSRELAY
                    // Added: joining from a link, the relay's connection (the
                    // first) and Ok without this menu (stdComm_WSRelay_StraightStep).
                    // The page's Join of an Imperial relay game: the Imperial
                    // Network Protocol's, which its game is on.
                    if ( stdComm_WSRelay_StraightStep(STDCOMM_WSRELAY_STRAIGHT_CONNECTION) )
                    {
                        jkGuiMultiplayer_aElements2[3].selectedTextEntry =
                            stdComm_WSRelay_StraightImperial() && stdComm_Imperial_WantsJoin() ? STDCOMM_IMPERIAL_CONNECTION : 0;
                        v3 = 1;
                    }
                    else
#endif
                    v3 = jkGuiRend_DisplayAndReturnClicked(&jkGuiMultiplayer_menu2);
#ifdef PLATFORM_WSRELAY
                    // Added: another connection chosen instead: the page's pick is dropped.
                    if ( v3 > 0 && jkGuiMultiplayer_aElements2[3].selectedTextEntry != STDCOMM_IMPERIAL_CONNECTION )
                        stdComm_Imperial_ForgetJoin();
#endif
                    if ( v3 > 0 )
                    {
                        // TODO if this is a ptr, fix it
                        v4 = stdComm_OpenConnection((void*)(intptr_t)jkGuiMultiplayer_aElements2[3].selectedTextEntry);
                        if ( v4 == 0x887700FA )
                        {
                            v24 = jkStrings_GetUniStringWithFallback("GUINET_NOTAVAIL");
                            v5 = jkStrings_GetUniStringWithFallback("GUINET_NETERROR");
                            jkGuiDialog_ErrorDialog(v5, v24);
                            v3 = -1;
                        }
                        else if ( v4 )
                        {
                            v25 = jkStrings_GetUniStringWithFallback("GUINET_NOCONNECT");
                            v6 = jkStrings_GetUniStringWithFallback("GUINET_NETERROR");
                            jkGuiDialog_ErrorDialog(v6, v25);
                            v3 = -1;
                        }
                        else
                        {
                            v3 = 1;
                        }
                    }
                    jkGuiRend_DarrayFree(&a1);
                    if ( v3 != 1 )
                        continue;
                    _memset(&v35, 0, sizeof(v35));
                    _memset(&jkGuiMultiplayer_stru_556168, 0, sizeof(jkGuiMultiplayer_stru_556168));
                    memset(&jkGui_guid_556040, 0, sizeof(GUID));
#ifdef PLATFORM_WSRELAY
                    // Added: none of the last visit's games until this visit's
                    // list is up. The list box starts empty, and a click on
                    // one of its rows, or a gamepad's Ok, picked the game
                    // listed there last time. Nor do they come back when the
                    // lobby is slow to answer (stdComm_WSRelay_ForgetList).
                    dplay_dword_55D618 = 0;
                    stdComm_WSRelay_ForgetList();
#endif
#if defined(PLATFORM_WSRELAY) && defined(QOL_IMPROVEMENTS)
                    // Added: no address box for the Imperial Network Protocol: its server
                    // comes from the page (stdComm_Imperial.c), not from here. (The box,
                    // element 11, is there with QOL_IMPROVEMENTS only.)
                    jkGuiMultiplayer_aElements3[11].bIsVisible = !stdComm_Imperial_bActive;
#endif
                    jkGuiRend_DarrayNewStr(&jkGuiMultiplayer_stru_5564A8, 8, 1);
                    jkGuiRend_DarrayReallocStr(&jkGuiMultiplayer_stru_5564A8, 0, 0);
                    jkGuiRend_SetClickableString(&jkGuiMultiplayer_aElements3[3], &jkGuiMultiplayer_stru_5564A8);
                    jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[9], &jkGuiMultiplayer_menu3, 0);
                    jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[5], &jkGuiMultiplayer_menu3, 0);
                    jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[4], &jkGuiMultiplayer_menu3, 0);
                    jkGuiRend_MenuSetReturnKeyShortcutElement(&jkGuiMultiplayer_menu3, &jkGuiMultiplayer_aElements3[9]);
                    jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMultiplayer_menu3, &jkGuiMultiplayer_aElements3[10]);
                    if ( jkGuiRend_DisplayAndReturnClicked(&jkGuiMultiplayer_menu3) != 1 )
                        goto LABEL_29;
                    break;
                case 101:
                    _memset(&v34, 0, sizeof(v34));
                    jkGuiRend_DarrayNewStr(&array, 4, 1);
                    jkGuiRend_DarrayFreeEntry(&array);
                    v14 = 0;
                    if ( jkGuiMultiplayer_numConnections )
                    {
                        v15 = jkGuiMultiplayer_aConnections;
                        do
                        {
                            jkGuiRend_DarrayReallocStr(&array, v15->name, 0);
                            ++v14;
                            ++v15;
                        }
                        while ( v14 < jkGuiMultiplayer_numConnections );
                    }
                    jkGuiRend_AddStringEntry(&array, 0, 0);
                    jkGuiRend_SetClickableString(&jkGuiMultiplayer_aElements2[3], &array);
                    jkGuiMultiplayer_aElements2[3].selectedTextEntry = 0;
                    jkGuiRend_MenuSetReturnKeyShortcutElement(&jkGuiMultiplayer_menu2, &jkGuiMultiplayer_aElements2[4]);
                    jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMultiplayer_menu2, &jkGuiMultiplayer_aElements2[5]);
                    v16 = jkGuiRend_DisplayAndReturnClicked(&jkGuiMultiplayer_menu2);
                    if ( v16 > 0 )
                    {
                        // TODO if this is a ptr, fix it
                        v17 = stdComm_OpenConnection((void*)(intptr_t)jkGuiMultiplayer_aElements2[3].selectedTextEntry);
                        if ( v17 == 0x887700FA )
                        {
                            v28 = jkStrings_GetUniStringWithFallback("GUINET_NOTAVAIL");
                            v18 = jkStrings_GetUniStringWithFallback("GUINET_NETERROR");
                            jkGuiDialog_ErrorDialog(v18, v28);
                            v16 = -1;
                        }
                        else if ( v17 )
                        {
                            v29 = jkStrings_GetUniStringWithFallback("GUINET_NOCONNECT");
                            v19 = jkStrings_GetUniStringWithFallback("GUINET_NETERROR");
                            jkGuiDialog_ErrorDialog(v19, v29);
                            v16 = -1;
                        }
                        else
                        {
                            v16 = 1;
                        }
                    }
                    jkGuiRend_DarrayFree(&array);
                    if ( v16 != 1 )
                        continue;
                    v20 = jkStrings_GetUniStringWithFallback("GUI_DEFAULT_GAME_NAME");
                    jk_snwprintf(v34.serverName, 0x20u, v20, jkPlayer_playerShortName);
                    if ( jkGuiNetHost_Show(&v34) != 1 )
                        goto LABEL_51;
                    do
                    {
                        sithNet_scorelimit = v34.scoreLimit;
                        sithNet_multiplayer_timelimit = v34.timeLimit;
                        if ( jkGuiBuildMulti_ShowLoad(&jkGuiMultiplayer_mpcInfo, v34.episodeGobName, v34.mapJklFname, 0, v34.maxRank, v34.multiModeFlags & MULTIMODEFLAG_1000) == 1 ) // MOTS altered: last arg
                        {
                            v21 = sithMulti_CreatePlayer(
                                      v34.serverName,
                                      v34.wPassword,
                                      v34.episodeGobName,
                                      v34.mapJklFname,
                                      v34.maxPlayers,
                                      v34.sessionFlags,
                                      v34.multiModeFlags,
                                      v34.tickRateMs,
                                      v34.maxRank);
                            if ( v21 == 0x88770118 )
                            {
                                v31 = jkStrings_GetUniStringWithFallback("GUINET_USERCANCEL");
                                v23 = jkStrings_GetUniStringWithFallback("GUINET_HOSTERROR");
                                jkGuiDialog_ErrorDialog(v23, v31);
                            }
                            else if ( v21 )
                            {
                                v30 = jkStrings_GetUniStringWithFallback("GUINET_NOCONNECT");
                                v22 = jkStrings_GetUniStringWithFallback("GUINET_HOSTERROR");
                                jkGuiDialog_ErrorDialog(v22, v30);
                            }
                            else if ( jkMain_loadFile2(v34.episodeGobName, v34.mapJklFname) )
                            {
                                return 1;
                            }
                        }
                    }
                    while ( jkGuiNetHost_Show(&v34) == 1 );
LABEL_51:
                    stdComm_CloseConnection();
                    continue;
                case 102:
                    jkGuiBuildMulti_Show();
                    continue;
                default:
                    continue;
            }
            break;
        }
        while ( 1 )
        {
            stdString_SafeWStrCopy(v35.sessionName, jkGuiMultiplayer_aElements3[5].wstr, 0x20);
            v7 = jkGuiMultiplayer_aElements3[3].selectedTextEntry;
            if ( jkGuiMultiplayer_aElements3[3].selectedTextEntry < 0 )
                v8 = 0;
            else
                v8 = jkGuiMultiplayer_aElements3[3].selectedTextEntry <= dplay_dword_55D618 - 1;
            if ( !v8 )
                goto LABEL_51;
#ifdef PLATFORM_WSRELAY
            // Also guard the character screen against a stale Ok shortcut.
            if ( stdComm_WSRelay_IsCampaign(v7) )
                goto LABEL_28;
#endif
            if ( jkGuiMultiplayer_aEntries[jkGuiMultiplayer_aElements3[3].selectedTextEntry].field_E0 == 10 )
                break;
            jkGuiDialog_ErrorDialog(jkStrings_GetUniStringWithFallback("GUINET_JOINERROR"), jkStrings_GetUniStringWithFallback("GUINET_WRONGVERSION"));
LABEL_28:
            jkGuiRend_MenuSetReturnKeyShortcutElement(&jkGuiMultiplayer_menu3, &jkGuiMultiplayer_aElements3[9]);
            jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMultiplayer_menu3, &jkGuiMultiplayer_aElements3[10]);
            if ( jkGuiRend_DisplayAndReturnClicked(&jkGuiMultiplayer_menu3) != 1 )
            {
LABEL_29:
                stdComm_EnumSessions2();
                stdComm_CloseConnection();
                goto LABEL_1;
            }
        }
        if ( jkGuiBuildMulti_ShowLoad(
                 &jkGuiMultiplayer_mpcInfo,
                 jkGuiMultiplayer_aEntries[jkGuiMultiplayer_aElements3[3].selectedTextEntry].episodeGobName,
                 jkGuiMultiplayer_aEntries[jkGuiMultiplayer_aElements3[3].selectedTextEntry].mapJklFname,
                 0,
                 jkGuiMultiplayer_aEntries[jkGuiMultiplayer_aElements3[3].selectedTextEntry].maxRank,
                 jkGuiMultiplayer_aEntries[jkGuiMultiplayer_aElements3[3].selectedTextEntry].multiModeFlags & MULTIMODEFLAG_1000) != 1 )
            goto LABEL_28;
#ifdef QOL_IMPROVEMENTS
        // HACK: Actually do passwords correctly
        int check = __wcscmp((const char16_t*)jkGuiMultiplayer_aEntries[jkGuiMultiplayer_aElements3[3].selectedTextEntry].wPassword, (const char16_t*)jkGuiMultiplayer_stru_556168.field_300);
#ifdef PLATFORM_WSRELAY
        // Added: not on the Imperial Network Protocol connection. Its game list
        // carries no passwords (the entry's is always empty), so every password
        // typed would fail here; the host checks it when we join (0x88770154).
        // Nor for a game whose lobby checks passwords: its list carries none
        // either, and the lobby turns a wrong one down when we join.
        if (stdComm_Imperial_bActive || stdComm_WSRelay_LobbyChecksPassword(v7))
            check = 0;
#endif
        if (check) {
            v27 = jkStrings_GetUniStringWithFallback("GUINET_WRONGPASSWORD");
            v11 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
            jkGuiDialog_ErrorDialog(v11, v27);
            goto LABEL_28;
        }

        wuRegistry_SetWString("lastConnectedHost", jkGuiMultiplayer_ipText);
#endif
        v10 = stdComm_Open(v7, v35.sessionName);
#ifdef PLATFORM_WSRELAY
        // Added: the host runs another mod, and the engine restarts into it
        // (g_should_exit is set). Back out of the menus without showing any.
        if ( v10 == STDCOMM_WSRELAY_RESTART )
        {
            jkGuiRend_DarrayFree(&jkGuiMultiplayer_stru_5564A8);
            stdComm_CloseConnection();
            return -1;
        }
#endif
        if ( v10 )
        {
            if ( v10 == 0x8877014A )
            {
#ifdef PLATFORM_WSRELAY
                // Added: it filled up after it was picked, and nothing has
                // loaded. Show it as full on the Join screen, as the list
                // would a moment later, rather than as an error.
                if ( v7 < dplay_dword_55D618 )
                {
                    jkGuiMultiplayer_aEntries[v7].numPlayers = jkGuiMultiplayer_aEntries[v7].maxPlayers;
                    jkGuiMultiplayer_sub_413E50(v7);
                }
                goto LABEL_28;
#endif
                v27 = jkStrings_GetUniStringWithFallback("GUINET_GAMEFULL");
                v11 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
            }
            else if ( v10 == 0x88770154 )
            {
                v27 = jkStrings_GetUniStringWithFallback("GUINET_WRONGPASSWORD");
                v11 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
            }
#ifdef PLATFORM_WSRELAY
            else if ( v10 == STDCOMM_WSRELAY_CAMPAIGN )
            {
                v27 = u"Campaign co-op requires a compatible desktop build. Choose Co-op, then Join Co-op on JK Zone.";
                v11 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
            }
            // Added: the lobby turned it down, because the game's host runs a
            // build that speaks another netcode. Says whose page to reload.
            else if ( v10 == STDCOMM_WSRELAY_NEWER || v10 == STDCOMM_WSRELAY_OLDER )
            {
                v27 = v10 == STDCOMM_WSRELAY_NEWER
                      ? u"That game runs a newer version. Reload this page, then join again."
                      : u"That game runs an older version. Its host needs to reload the page.";
                v11 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
            }
            // Added: the lobby checks the password, and won't for a while
            // after too many wrong ones. Not "wrong password": it didn't
            // check this one, which may be right.
            else if ( v10 == STDCOMM_WSRELAY_PASSWORD_WAIT )
            {
                v27 = u"Too many wrong passwords for this game. Wait a minute, then try again.";
                v11 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
            }
#endif
            else
            {
                v27 = jkStrings_GetUniStringWithFallback("GUINET_NOGAMECONNECT");
                v11 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
#ifdef PLATFORM_WSRELAY
                // Added: why, when the Imperial Network Protocol connection knows
                static char16_t wReason[160];
                if ( stdComm_Imperial_JoinErrorText(wReason, 160) )
                    v27 = wReason;
#endif
            }
            jkGuiDialog_ErrorDialog(v11, v27);
            goto LABEL_28;
        }
        v12 = v7;
#ifdef QOL_IMPROVEMENTS
        sithMulti_multiModeFlags = jkGuiMultiplayer_aEntries[v12].multiModeFlags; // TODO: why?
#endif
        stdString_SafeStrCopy(v35.mapJklFname, (const char *)jkGuiMultiplayer_aEntries[v12].mapJklFname, 0x20);
        stdString_SafeStrCopy(v35.episodeGobName, (const char *)jkGuiMultiplayer_aEntries[v12].episodeGobName, 0x20);
        v13 = jkGuiMultiplayer_aEntries[v12].tickRateMs;
        v35.tickRateMs = v13;
        jkGuiRend_DarrayFree(&jkGuiMultiplayer_stru_5564A8);
        sithMulti_InitTick(v35.tickRateMs);
        if ( !jkMain_loadFile2(v35.episodeGobName, v35.mapJklFname) )
            continue;
        return 1;
    }
}

int jkGuiMultiplayer_ShowSynchronizing()
{
    int v0; // esi
    void *v2; // [esp-4h] [ebp-8h]

    // Added
    stdBitmap_EnsureData(jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]);

    v2 = jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]->palette;
    g_submodeFlags |= 8u;
    jkGui_SetModeMenu(v2);
    jkGuiMultiplayer_aElements4[1].wstr = jkStrings_GetUniStringWithFallback("GUI_SYNCHRONIZING");
    jkGuiMultiplayer_menu4.idkFunc = jkGuiMultiplayer_idk;
    jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMultiplayer_menu4, &jkGuiMultiplayer_aElements4[2]);
    v0 = jkGuiRend_DisplayAndReturnClicked(&jkGuiMultiplayer_menu4);
    jkGui_SetModeGame();
    return v0;
}


int jkGuiMultiplayer_CogMsgHandleJoining(SithMessage *msg)
{
    char16_t *v2; // eax
    char16_t *v3; // [esp-4h] [ebp-4h]

    if ( (g_submodeFlags & 8) != 0 )
    {
        switch ( msg->pktData[0] )
        {
            case 0:
                jkGuiMultiplayer_aElements4[1].wstr = jkStrings_GetUniStringWithFallback("GUINET_JOININGOK");
                jkGuiRend_UpdateAndDrawClickable(&jkGuiMultiplayer_aElements4[1], &jkGuiMultiplayer_menu4, 1);
                return 1;
            case 1:
                jkGuiMultiplayer_aElements4[1].wstr = jkStrings_GetUniStringWithFallback("GUINET_JOININGBUSY");
                jkGuiRend_UpdateAndDrawClickable(&jkGuiMultiplayer_aElements4[1], &jkGuiMultiplayer_menu4, 1);
                return 1;
            case 3:
                v3 = jkStrings_GetUniStringWithFallback("GUINET_JOINCANCEL");
                v2 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
                goto LABEL_9;
            case 4:
                v3 = jkStrings_GetUniStringWithFallback("GUINET_WRONGCHECKSUM");
                v2 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
                goto LABEL_9;
            case 5:
                v3 = jkStrings_GetUniStringWithFallback("GUINET_GAMEFULL");
                v2 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
                goto LABEL_9;
            case 6:
                v3 = jkStrings_GetUniStringWithFallback("GUINET_WRONGLEVEL");
                v2 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
LABEL_9:
                jkGuiDialog_ErrorDialog(v2, v3);
                jkGuiMultiplayer_menu4.lastClicked = -2;
                sithMessage_StopProcessMessages();
                break;
            default:
                return 1;
        }
    }
    return 1;
}

void jkGuiMultiplayer_sub_4140B0(jkGuiMenu *pMenu)
{
    uint32_t v1; // eax
    int v2; // esi
    HRESULT v3; // eax
    char16_t *v4; // eax
    int v5; // ebp
    jkMultiEntry *v6; // ebx
    char16_t *v7; // eax
    int v8; // [esp-14h] [ebp-18h]
    char16_t *v9; // [esp-14h] [ebp-18h]
    int v10; // [esp+0h] [ebp-4h]

#ifdef PLATFORM_WSRELAY
    // Added: the relay's games, asked for below, are put up when they come
    // in, the same way as when stdComm_EnumSessions waited for them, which
    // held this screen still for a round trip to the lobby every 2 s.
    int bListIn = stdComm_WSRelay_ListReady();
    if ( g_app_suspended || bListIn )
#else
    if ( g_app_suspended )
#endif
    {
        v1 = stdPlatform_GetTimeMsec();
#ifdef PLATFORM_WSRELAY
        if ( bListIn || v1 > jkGuiMultiplayer_dword_5564E8 + 5000 )
#else
        if ( v1 > jkGuiMultiplayer_dword_5564E8 + 5000 )
#endif
        {
            v2 = -1;
            v10 = -1;
#ifdef PLATFORM_WSRELAY
            if ( bListIn )
                v3 = 0; // in jkGuiMultiplayer_aEntries now
            else
#endif
            {
                jkGuiMultiplayer_dword_5564E8 = v1;
                v3 = stdComm_EnumSessions(1, (char16_t *)jkGuiMultiplayer_aElements3[5].wstr);
            }
#ifdef PLATFORM_WSRELAY
            // Added: asked for, and put up when it's in (above).
            if ( v3 == STDCOMM_WSRELAY_LIST_LATER )
                return;
#endif
            if ( !v3 )
            {
                jkGuiRend_DarrayFreeEntry(&jkGuiMultiplayer_stru_5564A8);
                if ( dplay_dword_55D618 )
                {
                    v5 = 0;
                    if ( dplay_dword_55D618 > 0 )
                    {
                        v6 = jkGuiMultiplayer_aEntries;
                        do
                        {
                            char16_t* name = v6->serverName;
#ifdef PLATFORM_WSRELAY
                            char16_t campaignName[40] = u"[Co-op] ";
                            if ( stdComm_WSRelay_IsCampaign(v5) )
                            {
                                stdString_SafeWStrCopy(campaignName + 8, name, 32);
                                name = campaignName;
                            }
#endif
                            jkGuiRend_DarrayReallocStr(&jkGuiMultiplayer_stru_5564A8, name, 0);
                            if ( !memcmp(&jkGui_guid_556040, &v6->guidInstance, sizeof(GUID)) )
                                v10 = v5;
                            ++v5;
                            ++v6;
                        }
                        while ( v5 < dplay_dword_55D618 );
                        v2 = v10;
                    }
                    jkGuiRend_DarrayReallocStr(&jkGuiMultiplayer_stru_5564A8, 0, 0);
                    jkGuiRend_SetClickableString(&jkGuiMultiplayer_aElements3[3], &jkGuiMultiplayer_stru_5564A8);
                    jkGuiMultiplayer_aElements3[3].enableHover = 0;
                }
                else
                {
                    v8 = dplay_dword_55D618;
                    v4 = jkStrings_GetUniStringWithFallback("GUI_NOGAMESTOJOIN");
                    jkGuiRend_DarrayReallocStr(&jkGuiMultiplayer_stru_5564A8, v4, v8);
                    jkGuiMultiplayer_aElements3[3].enableHover = 1;
                }
                jkGuiMultiplayer_aElements3[3].selectedTextEntry = v2;
                jkGuiMultiplayer_sub_413E50(v2);
                v3 = 0;
#ifdef PLATFORM_WSRELAY
                // Added: joining from a link, Ok on its game, which the list
                // selected (stdComm_WSRelay_ShowList), on to the character
                // screen. Not when it isn't listed any more, nor when it has
                // no Ok (closed or full), nor with a password to type: the
                // player is on the join screen then, as after pressing Join.
                // The Imperial Network Protocol's list comes in on the ask
                // every 5 s (stdComm_EnumSessions), not as the lobby's does
                // (bListIn), and selects the page's game once it's listed
                // (stdComm_Imperial_EnumSessions), which ends its WantsJoin.
                // Not listed for 15 s: the join screen is the player's.
                int bStraightNow = bListIn;
                if ( stdComm_WSRelay_StraightImperial() && stdComm_WSRelay_StraightPending(STDCOMM_WSRELAY_STRAIGHT_LIST) )
                    bStraightNow = !stdComm_Imperial_WantsJoin() || !stdComm_WSRelay_StraightWaiting(15000);
                if ( bStraightNow && stdComm_WSRelay_StraightStep(STDCOMM_WSRELAY_STRAIGHT_LIST) )
                {
                    if ( v2 >= 0 && jkGuiMultiplayer_aElements3[9].bIsVisible
                         && !(jkGuiMultiplayer_aEntries[v2].sessionFlags & SESSIONFLAG_PASSWORD) )
                        pMenu->lastClicked = 1;
                    else
                    {
                        stdPlatform_Printf("OpenJKDF2: Joining from a link: the game isn't there to join (%d), staying on the join screen.\n", v2);
                        stdComm_WSRelay_TakeStraightImperial(0); // a join of the player's isn't straight
                    }
                }
#endif
            }
            if ( v3 == 0x88770118 )
            {
                pMenu->lastClicked = -1;
            }
            else if ( v3 )
            {
                v9 = jkStrings_GetUniStringWithFallback("GUINET_NOCONNECT");
                v7 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
                jkGuiDialog_ErrorDialog(v7, v9);
                pMenu->lastClicked = -1;
            }
            jkGuiRend_UpdateAndDrawClickable(&jkGuiMultiplayer_aElements3[3], &jkGuiMultiplayer_menu3, 1);
        }
    }
}

#ifdef PLATFORM_WSRELAY
static void jkGuiMultiplayer_Append(char16_t* pOut, int maxChars, const char16_t* pText)
{
    int n = _wcslen(pOut);
    while (*pText && n < maxChars - 1)
        pOut[n++] = *pText++;
    pOut[n] = 0;
}

// Added: the otherwise unused third line says what the listed game's mod
// means for joining it, and which hit rules its host plays by. The rules go
// short when both don't fit, and first, with the mod's words cut short, when
// even that doesn't.
static void jkGuiMultiplayer_DescribeGame(int idx)
{
    jkGuiElement* pElement = &jkGuiMultiplayer_aElements3[8];
    char16_t* pLine = (char16_t*)jkGuiMultiplayer_stru_556168.field_200;
    const int maxChars = sizeof(jkGuiMultiplayer_stru_556168.field_200) / sizeof(char16_t);
    stdFont* pFont = jkGui_stdFonts[pElement->textType];
    char16_t mod[128];
    char16_t hits[64];

    stdComm_WSRelay_DescribeMod(idx, mod, 128);
    for (int bShort = 0; bShort < 2; bShort++)
    {
        stdComm_WSRelay_DescribeHits(idx, bShort, hits, 64);
        // Added: a host that turned roleplay on (Host > Advanced, jkRoleplay.c) says so.
        if (idx >= 0 && (jkGuiMultiplayer_aEntries[idx].multiModeFlags & JKRP_MULTIMODEFLAG_ROLEPLAY))
            jkGuiMultiplayer_Append(hits, 64, hits[0] ? u"; Roleplay on" : u"Roleplay on");
        pLine[0] = 0;
        jkGuiMultiplayer_Append(pLine, maxChars, mod);
        if (mod[0] && hits[0])
            jkGuiMultiplayer_Append(pLine, maxChars, u"; ");
        jkGuiMultiplayer_Append(pLine, maxChars, hits);
        if (!pFont || stdFont_sub_4355F0(pFont, pLine) <= pElement->rect.width)
            return;
    }

    for (int keep = (int)_wcslen(mod) - 1; keep > 0; keep--)
    {
        mod[keep] = 0;
        pLine[0] = 0;
        jkGuiMultiplayer_Append(pLine, maxChars, hits);
        jkGuiMultiplayer_Append(pLine, maxChars, u"; ");
        jkGuiMultiplayer_Append(pLine, maxChars, mod);
        jkGuiMultiplayer_Append(pLine, maxChars, u"...");
        if (stdFont_sub_4355F0(pFont, pLine) <= pElement->rect.width)
            return;
    }
}
#endif

void jkGuiMultiplayer_sub_413E50(int idx)
{
    char16_t *v1; // eax
    char16_t *v2; // eax
    char16_t *v3; // eax
    char16_t *v4; // eax
    char16_t *v5; // eax
    int v6; // [esp-10h] [ebp-38h]
    int v7; // [esp-Ch] [ebp-34h]
    char16_t *v8; // [esp-8h] [ebp-30h]
    int v9; // [esp-4h] [ebp-2Ch]
    char v10[32]; // [esp+8h] [ebp-20h] BYREF

#ifdef PLATFORM_WSRELAY
    // Keep the room visible for discovery, including on a lobby whose web
    // status lacks mode flags. A link can select it but cannot submit Ok.
    if ( stdComm_WSRelay_IsCampaign(idx) )
    {
        jkGui_guid_556040 = jkGuiMultiplayer_aEntries[idx].guidInstance;
        memset(jkGuiMultiplayer_stru_556168.field_300, 0, sizeof(jkGuiMultiplayer_stru_556168.field_300));
        stdString_SafeWStrCopy(jkGuiMultiplayer_stru_556168.field_0, jkGuiMultiplayer_aEntries[idx].serverName, 32);
        stdString_SafeWStrCopy(jkGuiMultiplayer_stru_556168.field_100, u"Campaign co-op requires a compatible desktop build.", 128);
        stdString_SafeWStrCopy((char16_t*)jkGuiMultiplayer_stru_556168.field_200, u"Choose Co-op, then Join Co-op on JK Zone.", 128);
        jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[9], &jkGuiMultiplayer_menu3, 0);
        jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[5], &jkGuiMultiplayer_menu3, 0);
        jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[4], &jkGuiMultiplayer_menu3, 0);
    }
    else
#endif
    if ( idx >= 0 )
    {
        v1 = jkStrings_GetUniStringWithFallback("GUI_LEVEL");
        jk_snwprintf(
            jkGuiMultiplayer_stru_556168.field_0,
            0x80u,
            v1,
            jkGuiMultiplayer_aEntries[idx].serverName,
            jkGuiMultiplayer_aEntries[idx].episodeGobName,
            jkGuiMultiplayer_aEntries[idx].mapJklFname);
        stdString_snprintf(v10, 32, "RANK_%d_L", jkGuiMultiplayer_aEntries[idx].maxRank);
        v9 = jkGuiMultiplayer_aEntries[idx].maxRank;
        v8 = jkStrings_GetUniStringWithFallback(v10);
        v7 = jkGuiMultiplayer_aEntries[idx].maxPlayers;
        // Added: dedicated
        if (jkGuiMultiplayer_aEntries[idx].sessionFlags & SESSIONFLAG_ISDEDICATED) {
            v7 -= 1;
        }
        v6 = jkGuiMultiplayer_aEntries[idx].numPlayers;
        v2 = jkStrings_GetUniStringWithFallback("GUI_NUM_PLAYERS");
        jk_snwprintf(jkGuiMultiplayer_stru_556168.field_100, 0x80u, v2, v6, v7, v8, v9);
        jkGui_guid_556040 = jkGuiMultiplayer_aEntries[idx].guidInstance;
        if ( (jkGuiMultiplayer_aEntries[idx].sessionFlags & SESSIONFLAG_PASSWORD) != 0 )
        {
            v3 = jkStrings_GetUniStringWithFallback("GUINET_GAMEPASSWORD");
            __wcscat(jkGuiMultiplayer_stru_556168.field_100, v3);
            jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[5], &jkGuiMultiplayer_menu3, 1);
            jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[4], &jkGuiMultiplayer_menu3, 1);
        }
        else
        {
            jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[5], &jkGuiMultiplayer_menu3, 0);
            jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[4], &jkGuiMultiplayer_menu3, 0);
        }
        if ( (jkGuiMultiplayer_aEntries[idx].multiModeFlags & MULTIMODEFLAG_TEAMS) != 0 )
        {
            v4 = jkStrings_GetUniStringWithFallback("GUINET_GAMETEAM");
            __wcscat(jkGuiMultiplayer_stru_556168.field_100, v4);
        }
        if ( (jkGuiMultiplayer_aEntries[idx].sessionFlags & SESSIONFLAG_20) != 0 )
        {
            v5 = jkStrings_GetUniStringWithFallback("GUINET_GAMECLOSED");
            jk_snwprintf(jkGuiMultiplayer_stru_556168.field_100, 0x80u, v5);
            jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[9], &jkGuiMultiplayer_menu3, 0);
        }
#ifdef PLATFORM_WSRELAY
        // Added: like a closed game, a full one says so and has no Ok.
        // Joining it loaded the whole level only for the host to answer
        // "That game is full". The relay counts every seat in the room,
        // the host's included.
        else if ( jkGuiMultiplayer_aEntries[idx].maxPlayers > 0
                  && jkGuiMultiplayer_aEntries[idx].numPlayers >= jkGuiMultiplayer_aEntries[idx].maxPlayers )
        {
            __wcscat(jkGuiMultiplayer_stru_556168.field_100, u" / ");
            __wcscat(jkGuiMultiplayer_stru_556168.field_100, jkStrings_GetUniStringWithFallback("GUINET_GAMEFULL"));
            jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[9], &jkGuiMultiplayer_menu3, 0);
        }
#endif
        else
        {
            jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[9], &jkGuiMultiplayer_menu3, 1);
        }
#ifdef PLATFORM_WSRELAY
        jkGuiMultiplayer_DescribeGame(idx);
#endif
    }
    else
    {
        memset(&jkGuiMultiplayer_stru_556168.field_0, 0, 0x100u);
        memset(jkGuiMultiplayer_stru_556168.field_100, 0, 0x100u);
        memset(&jkGuiMultiplayer_stru_556168.field_200, 0, 0x100u);
        jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[9], &jkGuiMultiplayer_menu3, 0);
        jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[5], &jkGuiMultiplayer_menu3, 0);
        jkGuiRend_SetVisibleAndDraw(&jkGuiMultiplayer_aElements3[4], &jkGuiMultiplayer_menu3, 0);
        memset(&jkGui_guid_556040, 0, sizeof(GUID));
    }
    jkGuiRend_UpdateAndDrawClickable(&jkGuiMultiplayer_aElements3[6], &jkGuiMultiplayer_menu3, 1);
    jkGuiRend_UpdateAndDrawClickable(&jkGuiMultiplayer_aElements3[7], &jkGuiMultiplayer_menu3, 1);
    jkGuiRend_UpdateAndDrawClickable(&jkGuiMultiplayer_aElements3[8], &jkGuiMultiplayer_menu3, 1);
}

int jkGuiMultiplayer_sub_413E00(jkGuiElement *pElement, jkGuiMenu *pMenu, int32_t mouseX, int32_t mouseY, int bRedraw)
{
    int v5; // eax

    jkGuiRend_ClickSound(pElement, pMenu, mouseX, mouseY, bRedraw);
    if ( jkGuiMultiplayer_aElements3[3].selectedTextEntry < 0 )
        v5 = 0;
    else
        v5 = jkGuiMultiplayer_aElements3[3].selectedTextEntry <= dplay_dword_55D618 - 1;
    if ( v5 )
        jkGuiMultiplayer_sub_413E50(jkGuiMultiplayer_aElements3[3].selectedTextEntry);
    return 0;
}

// MOTS added: Weird random waits?
void jkGuiMultiplayer_idk(jkGuiMenu *pMenu)
{
    uint32_t v1; // eax
    char16_t *v2; // eax
    char16_t *v3; // [esp-4h] [ebp-4h]

    if ( stdComm_dword_8321E0 && (g_submodeFlags & 8) != 0 )
    {
        v1 = stdPlatform_GetTimeMsec();
        if ( v1 <= jkGuiMultiplayer_dword_5564EC + 2000 || (jkGuiMultiplayer_dword_5564EC = v1, sithMulti_SendJoinRequest(sithNet_serverNetId)) )
        {
            sithMessage_ProcessMessages();
            if ( (g_submodeFlags & 8) == 0 )
                pMenu->lastClicked = 1;
        }
        else
        {
            v3 = jkStrings_GetUniStringWithFallback("GUINET_NOGAMECONNECT");
            v2 = jkStrings_GetUniStringWithFallback("GUINET_JOINERROR");
            jkGuiDialog_ErrorDialog(v2, v3);
            pMenu->lastClicked = -2;
        }
    }
}

int jkGuiMultiplayer_Show2()
{
    int result; // eax
    int v1; // eax
    int v2; // esi
    HRESULT v3; // eax
    char16_t *v4; // eax
    char16_t *v5; // eax
    char16_t *v6; // [esp-4h] [ebp-14Ch]
    char16_t *v7; // [esp-4h] [ebp-14Ch]
    jkMultiEntry3 v8; // [esp+8h] [ebp-140h] BYREF

    memset(&v8, 0, sizeof(v8));
    if ( stdComm_dword_8321F8 )
    {
        if ( stdComm_dword_8321F8 != 1 )
        {
            result = stdComm_dword_8321F8 - 2;
            if ( stdComm_dword_8321F8 != 2 )
                return result;
            g_submodeFlags |= 8;

            // Added
            stdBitmap_EnsureData(jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]);

            jkGui_SetModeMenu(jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]->palette);
            jkGuiMultiplayer_aElements4[1].wstr = jkStrings_GetUniStringWithFallback("GUINET_WAITHOSTSETTINGS");
            jkGuiMultiplayer_menu4.idkFunc = jkGuiMultiplayer_sub_4142C0;
            jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMultiplayer_menu4, &jkGuiMultiplayer_aElements4[2]);
            v2 = jkGuiRend_DisplayAndReturnClicked(&jkGuiMultiplayer_menu4);
            jkGui_SetModeGame();
            if ( v2 == 1
              && jkGuiBuildMulti_ShowLoad(&jkGuiMultiplayer_mpcInfo, jkGuiMultiplayer_multiEntry.episodeGobName, jkGuiMultiplayer_multiEntry.mapJklFname, 0, jkGuiMultiplayer_multiEntry.maxRank, jkGuiMultiplayer_multiEntry.multiModeFlags & MULTIMODEFLAG_1000) == 1 )
            {
                sithMulti_InitTick(jkGuiMultiplayer_multiEntry.tickRateMs);
                jkMain_loadFile2(jkGuiMultiplayer_multiEntry.episodeGobName, jkGuiMultiplayer_multiEntry.mapJklFname);
                return 1;
            }
            goto LABEL_10;
        }
        if ( jkGuiNetHost_Show(&v8) != 1
          || (sithNet_scorelimit = v8.scoreLimit,
              sithNet_multiplayer_timelimit = v8.timeLimit,
              jkGuiBuildMulti_ShowLoad(&jkGuiMultiplayer_mpcInfo, v8.episodeGobName, v8.mapJklFname, 0, v8.maxRank, v8.multiModeFlags & MULTIMODEFLAG_1000) != 1) )
        {
LABEL_10:
            stdComm_CloseConnection();
            return -1;
        }
        v3 = sithMulti_CreatePlayer(
                 v8.serverName,
                 v8.wPassword,
                 v8.episodeGobName,
                 v8.mapJklFname,
                 v8.maxPlayers,
                 v8.sessionFlags,
                 v8.multiModeFlags,
                 v8.tickRateMs,
                 v8.maxRank);
        if ( v3 == 0x88770118 )
        {
            v7 = jkStrings_GetUniStringWithFallback("GUINET_USERCANCEL");
            v5 = jkStrings_GetUniStringWithFallback("GUINET_HOSTERROR");
            jkGuiDialog_ErrorDialog(v5, v7);
        }
        else
        {
            if ( !v3 )
            {
                jkMain_loadFile2(v8.episodeGobName, v8.mapJklFname);
                return 1;
            }
            v6 = jkStrings_GetUniStringWithFallback("GUINET_NOCONNECT");
            v4 = jkStrings_GetUniStringWithFallback("GUINET_HOSTERROR");
            jkGuiDialog_ErrorDialog(v4, v6);
        }
    }
    return -1;
}

void jkGuiMultiplayer_sub_4142C0(jkGuiMenu *pMenu)
{
    uint32_t v1; // eax

    if ( stdComm_dword_8321E0 )
    {
        v1 = stdPlatform_GetTimeMsec();
        if ( v1 > jkGuiMultiplayer_dword_5564F0 + 2000 )
        {
            jkGuiMultiplayer_dword_5564F0 = v1;
            DirectPlay_IdkSessionDesc(&jkGuiMultiplayer_multiEntry);
            if ( jkGuiMultiplayer_multiEntry.field_E0 )
            {
                jkGuiMultiplayer_checksumSeed = jkGuiMultiplayer_multiEntry.checksumSeed;
                pMenu->lastClicked = 1;
            }
        }
    }
}

int jkGuiMultiplayer_sub_413C80(Darray *pDarray, jkGuiElement *pElement, int a3)
{
    uint32_t v3; // esi
    sith_dplay_connection *v4; // edi
    int result; // eax

    jkGuiRend_DarrayFreeEntry(pDarray);
    v3 = 0;
    if ( jkGuiMultiplayer_numConnections )
    {
        v4 = jkGuiMultiplayer_aConnections;
        do
        {
            jkGuiRend_DarrayReallocStr(pDarray, v4->name, 0);
            ++v3;
            ++v4;
        }
        while ( v3 < jkGuiMultiplayer_numConnections );
    }
    jkGuiRend_AddStringEntry(pDarray, 0, 0);
    jkGuiRend_SetClickableString(pElement, pDarray);
    result = a3;
    pElement->selectedTextEntry = a3;
    return result;
}

int jkGuiMultiplayer_ShowWaitHostSettings()
{
    int v0; // esi
    void *v2; // [esp-4h] [ebp-8h]

    // Added
    stdBitmap_EnsureData(jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]);

    v2 = jkGui_stdBitmaps[JKGUI_BM_BK_MULTI]->palette;
    g_submodeFlags |= 8u;
    jkGui_SetModeMenu(v2);
    jkGuiMultiplayer_aElements4[1].wstr = jkStrings_GetUniStringWithFallback("GUINET_WAITHOSTSETTINGS");
    jkGuiMultiplayer_menu4.idkFunc = jkGuiMultiplayer_sub_4142C0;
    jkGuiRend_MenuSetEscapeKeyShortcutElement(&jkGuiMultiplayer_menu4, &jkGuiMultiplayer_aElements4[2]);
    v0 = jkGuiRend_DisplayAndReturnClicked(&jkGuiMultiplayer_menu4);
    jkGui_SetModeGame();
    return v0;
}
