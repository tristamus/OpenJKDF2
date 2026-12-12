// End-to-end C/WASM + AddressSanitizer regression suite for Mysteries of the Sith
// controls, persistence, spectator mode, and POSIX file/extension parity.
//
// Run via:
//   sh packaging/wasm/test/mots-controls-test.sh [wasm_build_dir]

#include "types.h"
#include "globals.h"
#include "stdPlatform.h"
#include "jk.h"
#include "types_enums.h"
#include "General/Darray.h"
#include "General/stdBitmap.h"
#include "General/stdFont.h"
#include "General/stdConffile.h"
#include "General/stdFileUtil.h"
#include "General/stdFnames.h"
#include "General/stdJSON.h"
#include "General/stdString.h"
#include "Devices/sithControl.h"
#include "Platform/stdControl.h"
#include "Platform/SDL2/stdMouseSpikes.h"
#include "Platform/wuRegistry.h"
#include "Gui/jkGUI.h"
#include "Gui/jkGUIRend.h"
#include "Gui/jkGUIDialog.h"
#include "Gui/jkGUIKeyboard.h"
#include "Gui/jkGUIJoystick.h"
#include "Gui/jkGUIControlSaveLoad.h"
#include "Gui/jkGUIPlayer.h"
#include "Gui/jkGUIMain.h"
#include "World/jkPlayer.h"
#include "Gameplay/sithPlayer.h"
#include "World/sithWeapon.h"
#include "Gameplay/sithInventory.h"
#include "Main/sithCvar.h"
#include "Dss/sithMulti.h"
#include "Gui/jkGUIMultiplayer.h"
#include "Gui/jkGUINetHost.h"
#include "Main/jkStrings.h"
#include "Main/jkHudInv.h"
#include "Main/jkGame.h"
#include "Main/jkMain.h"
#include "Main/jkSmack.h"
#include "Main/Main.h"
#include "Win95/Window.h"
#include "Win95/Windows.h"
#include "Win95/stdDisplay.h"
#include "Win95/stdGdi.h"
#include "Platform/std3D.h"
#include "Platform/Networking/WSRelay/stdComm_WSRelay.h"
#include "wprintf.h"
#include "fcaseopen.h"

#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>
#include <math.h>
#include <assert.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures = 0;
static int checks = 0;

#define CHECK(cond, ...) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        printf("FAIL %s:%d: ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); \
        printf("\n"); \
    } \
} while (0)

// --- Engine globals and host services used by the production TUs ---

int32_t Main_bMotsCompat = 0;
int32_t Main_bDwCompat = 0;
int32_t Main_bDroidWorks = 0;
int32_t Main_bDedicatedServer = 0;
int32_t Main_bHeadless = 0;
int32_t Main_bVerboseNetworking = 0;
int32_t Main_bDwCogVerbs = 0;
int32_t Main_bEnhancedCogVerbs = 0;

#define FAST_MISSION_TEXT_DEFAULT (0)

stdControlAxisValue_t Window_lastXRel, Window_lastYRel;
int Window_screenXSize = 800, Window_screenYSize = 600;
static int lockKind;
static int Window_wasmIsPointerLocked(void) { return lockKind != 0; }
static int Window_wasmMouseMayJump(void) { return lockKind == 1; }
static int Window_wasmMouseLockKind(void) { return lockKind; }
int Window_isHiDpi = 0;
int Window_isFullscreen = 0;
int Window_isHiDpi_tmp = 0;
int Window_isFullscreen_tmp = 0;

int jkPlayer_fov = 90;
int jkPlayer_fovIsVertical = 1;
int jkPlayer_enableTextureFilter = 0;
int jkPlayer_enableOrigAspect = 0;
int jkPlayer_enableBloom = 0;
int jkPlayer_enableSaberGlow = 1;
int jkPlayer_enableProjectileGlow = 1;
int jkPlayer_fpslimit = 0;
int jkPlayer_enableVsync = 1;
flex_t jkPlayer_ssaaMultiple = 1.0f;
int jkPlayer_enableSSAO = 0;
flex_t jkPlayer_gamma = 1.0f;
int jkPlayer_bHasLoadedSettingsOnce = 0;
int jkPlayer_bEnableJkgm = 1;
int jkPlayer_bEnableTexturePrecache = 1;
int jkPlayer_bKeepCorpses = 0;
int jkPlayer_bFastMissionText = 0;
int jkPlayer_bUseOldPlayerPhysics = 0;
int jkPlayer_bLedgeSqueeze = 0;
flex_t JKPLAYER_HUDSCALE_SETTING = 2.0f;
flex_t jkPlayer_crosshairLineWidth = 1.0f;
flex_t jkPlayer_crosshairScale = 1.0f;
flex_t jkPlayer_canonicalCogTickrate = CANONICAL_COG_TICKRATE;
flex_t jkPlayer_canonicalPhysTickrate = 0.04f;
int jkPlayer_setCrosshairOnLightsaber = 1;
int jkPlayer_setCrosshairOnFist = 1;
int jkPlayer_setCrosshairThirdPerson = 0;
int jkPlayer_bDisableWeaponWaggle = 0;
int jkPlayer_bDisableStrafeTilt = 0;
int jkPlayer_bDisableWeaponShake = 0;
int jkPlayer_bEnableEmissiveTextures = 1;
int jkPlayer_bEnableClassicLighting = 0;
#ifdef FIXED_TIMESTEP_PHYS
int jkPlayer_bJankyPhysics = 0;
#endif
#ifdef JKM_DSS
jkPlayerInfo jkPlayer_aMotsInfos[NUM_JKPLAYER_THINGS] = {0};
jkBubbleInfo jkPlayer_aBubbleInfo[NUM_JKPLAYER_THINGS] = {0};
int jkPlayer_personality = 0;
flex_t jkPlayer_aMultiParams[0x100];
#endif
int jkGuiNetHost_bIsDedicated = 0;

int jkQuakeConsole_bOpen = 0;
int stdComm_WSRelay_bViewer = 0;
int jkCredits_cdOverride = 0;

static stdBitmap dummyBitmap;
static stdFont dummyFonts[16];
static StdDisplayInfo dummyVideoDev;

static void *testAlloc(uint32_t n) { return calloc(1, n ? n : 1); }
static void testFree(void *p) { free(p); }
static void *testRealloc(void *p, uint32_t n) { return realloc(p, n ? n : 1); }

static stdFile_t testFileOpen(const char *fpath, const char *mode)
{
    char fixed[512];
    stdString_SafeStrCopy(fixed, fpath, sizeof(fixed));
    for (char *p = fixed; *p; ++p)
        if (*p == '\\') *p = '/';
    FILE *fp = fcaseopen(fixed, mode);
    return (stdFile_t)(intptr_t)fp;
}
static int testFileClose(stdFile_t f) { return f ? fclose((FILE *)(intptr_t)f) : 0; }
static size_t testFileRead(stdFile_t f, void *out, size_t len) { return f ? fread(out, 1, len, (FILE *)(intptr_t)f) : 0; }
static size_t testFileWrite(stdFile_t f, void *in, size_t len) { return f ? fwrite(in, 1, len, (FILE *)(intptr_t)f) : 0; }
static const char *testFileGets(stdFile_t f, char *out, size_t max) { return f ? fgets(out, (int)max, (FILE *)(intptr_t)f) : NULL; }
static int testFileEof(stdFile_t f) { return f ? feof((FILE *)(intptr_t)f) : 1; }
static int testFseek(stdFile_t f, int offs, int mode) { return f ? fseek((FILE *)(intptr_t)f, offs, mode) : -1; }
static int testFtell(stdFile_t f) { return f ? (int)ftell((FILE *)(intptr_t)f) : -1; }

static HostServices hs;
static uint32_t fakeClockMs = 1000;
uint32_t stdPlatform_GetTimeMsec(void) { fakeClockMs += 16; return fakeClockMs; }
int stdPlatform_Printf(const char *fmt, ...) { (void)fmt; return 0; }

int util_FileExistsLowLevel(const char *fpath)
{
    stdFile_t f = testFileOpen(fpath, "rb");
    if (!f) return 0;
    testFileClose(f);
    return 1;
}
int util_FileExists(const char *fpath) { return util_FileExistsLowLevel(fpath); }

stdFile_t jkRes_FileOpen(const char *fpath, const char *mode) { return testFileOpen(fpath, mode); }
int jkRes_FileClose(stdFile_t f) { return testFileClose(f); }
size_t jkRes_FileRead(stdFile_t f, void *out, size_t len) { return testFileRead(f, out, len); }
size_t jkRes_FileWrite(stdFile_t f, void *in, size_t len) { return testFileWrite(f, in, len); }
char *jkRes_FileGets(stdFile_t f, char *out, size_t max) { return (char *)testFileGets(f, out, max); }
char16_t *jkRes_FileGetws(stdFile_t f, char16_t *out, size_t max) { (void)f; (void)out; (void)max; return NULL; }
int jkRes_FEof(stdFile_t f) { return testFileEof(f); }

// --- Localized string lookup stub returning stable UTF-16 labels ---

static char16_t stringPool[128][64];
static char stringKeys[128][64];
static int stringPoolCount = 0;

char16_t *jkStrings_GetUniString(const char *key)
{
    if (!key) return NULL;
    for (int i = 0; i < stringPoolCount; ++i) {
        if (!strcmp(stringKeys[i], key))
            return stringPool[i];
    }
    int idx = stringPoolCount < 127 ? stringPoolCount++ : 127;
    stdString_SafeStrCopy(stringKeys[idx], key, sizeof(stringKeys[idx]));
    if (!strcmp(key, "GUI_HIT_KEY_TO_ATTACH") || !strcmp(key, "GUI_ALREADY_BOUND_Q") || !strcmp(key, "GUI_CONFIRM_REMOVE_PLAYER")) {
        stdString_CharToWchar(stringPool[idx], "%ls", 63);
    } else {
        stdString_CharToWchar(stringPool[idx], key, 63);
    }
    stringPool[idx][63] = 0;
    return stringPool[idx];
}
char16_t *jkStrings_GetUniStringWithFallback(const char *key) { return jkStrings_GetUniString(key); }

// --- Minimal SDL keyboard mock for stdControl_SDL2 ---

static bool fakeSdlKeys[256];
const bool *SDL_GetKeyboardState(int *numkeys)
{
    if (numkeys) *numkeys = 256;
    return fakeSdlKeys;
}

int stdControl_Open(void)
{
    stdControl_bOpen = 1;
    stdControl_bControlsActive = 1;
    stdControl_Flush();
    return 1;
}
int stdControl_Close(void)
{
    stdControl_bOpen = 0;
    stdControl_bControlsActive = 0;
    return 1;
}
void stdControl_SetActivation(int a)
{
    stdControl_bControlsActive = a;
}

// --- Minimal GUI renderer state & programmable modal driver ---

static jkGuiMenu *jkGuiRend_activeMenu = NULL;
static jkGuiElement *jkGuiRend_pEscapeKeyClicked = NULL;
static int32_t jkGuiRend_bIsSurfaceValid = 0;
static int32_t jkGuiRend_lastKeyScancode = 0;
static int32_t jkGuiRend_mouseX = 0;
static int32_t jkGuiRend_mouseY = 0;
static int32_t jkGuiRend_bShiftDown = 0;
static int32_t jkGuiRend_mouseXLatest = 0;
static int32_t jkGuiRend_mouseYLatest = 0;
static uint32_t jkGuiRend_mouseLatestMs = 0;
static HCURSOR jkGuiRend_hCursor = 0;

void stdComm_Close(void) {}

static int plainButtonClick(jkGuiElement *el, jkGuiMenu *menu, int32_t x, int32_t y, BOOL redraw)
{
    (void)menu; (void)x; (void)y; (void)redraw;
    return el->hoverId;
}

static jkGuiElementHandlers jkGuiRend_elementHandlers[8] = {
    { NULL, NULL, plainButtonClick },
    { NULL, NULL, plainButtonClick },
    { NULL, NULL, NULL },
    { NULL, NULL, NULL },
    { NULL, NULL, NULL },
    { NULL, NULL, NULL },
    { NULL, NULL, NULL },
    { NULL, NULL, NULL },
};

void jkGuiRend_Paint(jkGuiMenu *menu) { (void)menu; }
void jkGuiRend_UpdateAndDrawClickable(jkGuiElement *el, jkGuiMenu *menu, BOOL force) { (void)el; (void)menu; (void)force; }
void jkGuiRend_UpdateDrawMenu(jkGuiMenu *menu) { (void)menu; }
void jkGuiRend_PlayWav(char *fpath) { (void)fpath; }
void jkGuiRend_SetCursorVisible(int32_t visible) { (void)visible; }
void jkGuiRend_RenderFocused(jkGuiMenu *menu, jkGuiElement *el) { if (menu) menu->focusedElement = el; }
void jkGuiRend_FocusNextElement(jkGuiMenu *menu) { (void)menu; }
void jkGuiRend_FocusPrevElement(jkGuiMenu *menu) { (void)menu; }
void jkGuiRend_UpdateMouse(void) {}

static int yesNoAnswer = 1;
static int yesNoCalls = 0;
static int errorDialogCalls = 0;
int jkGuiDialog_YesNoDialog(char16_t *title, char16_t *msg) { (void)title; (void)msg; yesNoCalls++; return yesNoAnswer; }
void jkGuiDialog_ErrorDialog(char16_t *title, char16_t *msg) { (void)title; (void)msg; errorDialogCalls++; }

void jkGui_InitMenu(jkGuiMenu *menu, stdBitmap *bg)
{
    (void)bg;
    if (!menu || !menu->paElements) return;
    for (jkGuiElement *iter = menu->paElements; iter->type != ELEMENT_END; ++iter) {
        iter->hintText = iter->origHintText;
        iter->str = iter->origStr;
    }
}
int jkGui_MessageBeep(void) { return 0; }
int jkGui_SetModeMenu(const void *pal) { (void)pal; return 1; }
void jkGui_SetModeGame(void) {}
void jkGui_sub_412E20(jkGuiMenu *menu, int a, int b, int c) { (void)menu; (void)a; (void)b; (void)c; }
void jkGuiSetup_sub_412EF0(jkGuiMenu *menu, BOOL a) { (void)menu; (void)a; }
int stdBitmap_EnsureData(stdBitmap *b) { (void)b; return 1; }
stdBitmap *stdBitmap_Load(char *f, int a, int b) { (void)f; (void)a; (void)b; return &dummyBitmap; }
void stdBitmap_Free(stdBitmap *b) { (void)b; }
stdFont *stdFont_Load(char *f, int a, int b) { (void)f; (void)a; (void)b; return &dummyFonts[0]; }
void stdFont_Free(stdFont *f) { (void)f; }

// Stubs for sub-menus referenced by jkGUIMain / jkGUIPlayer / jkPlayer / Main_StartupViewer
int jkGuiSingleplayer_Show(void) { return 1; }
int jkGuiMultiplayer_Show(void) { return 1; }
int jkGuiMultiplayer_Show2(void) { return 1; }
void jkGuiSetup_Show(void) {}
void jkGuiMods_Show(void) {}
void jkGuiMain_ShowModLibrary(void) {}
int jkGuiLibrary_ShowMods(int a, int b, int c) { (void)a; (void)b; (void)c; return 0; }
int jkGuiLibrary_ModsAvailable(void) { return 0; }
int jkMain_SwitchTo12(void) { return 0; }
int jkMain_SwitchTo13(void) { return 0; }
void jkMain_FixRes(void) {}
int jkMain_loadFile2(char *ep, char *map) { (void)ep; (void)map; return 1; }
int jkMain_LoadLevelSingleplayer(char *ep, char *map) { (void)ep; (void)map; return 1; }
int Windows_ErrorMsgboxWide(const char *fmt, ...) { (void)fmt; return 0; }
int jkPlayer_CheckSubFolder(char *n) { (void)n; return 0; }
int jkPlayer_RepairConf(char16_t *n) { (void)n; return 0; }
void sithPlayer_Initialize(int a) { (void)a; }
int sithCvar_ResetLocals(void) { return 1; }
int sithCvar_SaveGlobals(void) { return 1; }
int sithCvar_SaveLocals(const char *p) { (void)p; return 1; }
int sithCvar_LoadLocals(const char *p) { (void)p; return 1; }
void jkPlayer_SetRank(int r) { (void)r; }
void sithWeapon_InitDefaults(void) {}
void jkGame_SetDefaultSettings(void) {}
int jkPlayer_WriteOptionsConf(void) { return stdConffile_Printf("options 1\n"); }
int jkPlayer_ReadOptionsConf(void) { return stdConffile_ReadLine(); }
int sithWeapon_WriteConf(void) { return stdConffile_Printf("weapons 1\n"); }
int sithWeapon_ReadConf(void) { return stdConffile_ReadLine(); }
void Window_SetHiDpi(int a) { Window_isHiDpi = a; }
void Window_SetFullscreen(int a) { Window_isFullscreen = a; }
void std3D_UpdateSettings(void) {}
int std3D_StartScene(void) { return 1; }
int std3D_EndScene(void) { return 1; }
int sithOpenStatic(char *f) { (void)f; return 1; }
void Window_SetDrawHandlers(WindowDrawHandler_t a, WindowDrawHandler_t b) { (void)a; (void)b; }
int stdDisplay_DrawAndFlipGdi(uint32_t a) { (void)a; return 1; }
int stdDisplay_SetCooperativeLevel(uint32_t a) { (void)a; return 1; }
void sithMulti_InitTick(uint32_t t) { (void)t; }

typedef struct sithCommandBind sithCommandBind;
int sithCommand_IsKeyBound(int dik) { (void)dik; return 0; }

// Force/inventory availability tracking for [UP-6] and ACTIVATE0..31 tests
static int invAvailable[SITHBIN_NUMBINS];
static flex_t invAmount[SITHBIN_NUMBINS];
static flex_t testStarsAlign = 0.0f;

void sithPlayer_SetInvItemAvailable(int binIdx, int bAvailable)
{
    if (binIdx >= 0 && binIdx < SITHBIN_NUMBINS)
        invAvailable[binIdx] = bAvailable;
}
void sithPlayer_SetInvItemAmount(int binIdx, flex_t amt)
{
    if (binIdx >= 0 && binIdx < SITHBIN_NUMBINS)
        invAmount[binIdx] = amt;
}
flex_t jkPlayer_CalcStarsAlign(void) { return testStarsAlign; }

// Menu steps run locally in this profile test.
int stdComm_WSRelay_StraightStep(int step) { (void)step; return 0; }
int stdComm_WSRelay_StraightPending(int step) { (void)step; return 0; }

static int viewerOpenResult = 1;
int stdComm_WSRelay_ViewerOpen(char *ep, int epSz, char *map, int mapSz, int *modeFlags)
{
    stdString_SafeStrCopy(ep, "jkm_mp", epSz);
    stdString_SafeStrCopy(map, "mots_arena.jkl", mapSz);
    if (modeFlags) *modeFlags = 0;
    return viewerOpenResult;
}
void stdComm_WSRelay_ViewerNoLevel(const char *ep) { (void)ep; }

int jkHudInv_InitItems(void)
{
    for (int i = 0; i < 32; ++i)
        sithControl_RegisterKeyFunction(INPUT_FUNC_ACTIVATE0 + i);
    return 1;
}
void jkHudInv_InputInit(void) {}

// Include extracted verbatim production functions
#include "extracted.inc"

typedef int32_t (*MenuDriverFn)(jkGuiMenu *menu);
static MenuDriverFn currentMenuDriver = NULL;

int32_t jkGuiRend_DisplayAndReturnClicked(jkGuiMenu *menu)
{
    jkGuiMenu *prev = jkGuiRend_activeMenu;
    jkGuiRend_activeMenu = menu;
    menu->lastClicked = 0;
    int32_t res = currentMenuDriver ? currentMenuDriver(menu) : -1;
    jkGuiRend_activeMenu = prev;
    return res;
}

static int findBoundKey(int funcIdx, int expectedDik)
{
    stdControlKeyInfo *info = &sithControl_aInputFuncToKeyinfo[funcIdx];
    for (uint32_t i = 0; i < info->numEntries; ++i) {
        if ((info->aEntries[i].flags & INPUT_MAPPING_FLAG_AXIS) == 0 &&
            (int)info->aEntries[i].dxKeyNum == expectedDik)
            return 1;
    }
    return 0;
}

// --- Test 1: Bugs 2A, 2B, 2C, 3B (Keyboard Delete capture in-game, Esc cancel, DIK names, Joy2 B17..32) ---

static int kbDriverStage = 0;
static int32_t keyboardCaptureDriver(jkGuiMenu *menu)
{
    LRESULT unused = 0;
    kbDriverStage++;

    // Find the first row for INPUT_FUNC_JUMP (which already has DIK_SPACE bound).
    int jumpRow = -1;
    for (int i = 0; menu->paElements[12].unistr && menu->paElements[12].unistr[i].str; ++i) {
        jkGuiKeyboardEntry *entry = menu->paElements[12].unistr[i].pKeyboardEntry;
        if (entry && entry->inputFuncIdx == INPUT_FUNC_JUMP && entry->dxKeyNum != -1) {
            jumpRow = i;
            break;
        }
    }
    CHECK(jumpRow >= 0, "found primary Jump row in jkGuiKeyboard");
    if (jumpRow < 0) return -1;
    menu->paElements[12].selectedTextEntry = jumpRow;
    jkGuiKeyboard_ControlListClicked(&menu->paElements[12], menu, 0, 0, 0);
    CHECK(menu->paElements[14].bIsVisible == 1, "Remove button visible when primary binding selected");

    // Click Add while in-game (stdControl_bOpen == 1, stdControl_bControlsActive started 0).
    jkGuiRend_InvokeClicked(&menu->paElements[13], menu, 0, 0, 0);
    CHECK(jkGuiKeyboard_bOnceIdk == 1, "Add enters capture mode");
    CHECK(stdControl_bControlsActive == 1, "Bug 2A: stdControl_bControlsActive stays 1 during in-game capture");
    CHECK(menu->paElements[13].bIsVisible == 0, "Bug 2B: Add hidden during capture");
    CHECK(menu->paElements[14].bIsVisible == 0, "Bug 2B: Remove (VK_DELETE shortcut) hidden during capture");
    CHECK(menu->paElements[15].bIsVisible == 0 && menu->paElements[16].bIsVisible == 0 && menu->paElements[17].bIsVisible == 0,
          "Bug 2B: Ok/Cancel/Restore hidden during capture");
    CHECK(menu->pEscapeKeyShortcutElement == NULL && menu->pReturnKeyShortcutElement == NULL,
          "Bug 2B: Menu Return/Escape shortcuts cleared during capture");

    // Idle frame before key press: stdControl_bControlsActive must remain 1!
    menu->idkFunc(menu);
    CHECK(jkGuiKeyboard_bOnceIdk == 1 && stdControl_bControlsActive == 1,
          "Bug 2A: idle frame during capture keeps stdControl_bControlsActive == 1");

    // Simulate a single-frame browser tap of Delete:
    // 1) Window_SdlUpdate dispatches WM_KEYFIRST VK_DELETE to jkGuiRend_WindowHandler AND latches SDL_SCANCODE_DELETE.
    // 2) Key is already released (fakeSdlKeys[SDL_SCANCODE_DELETE] == false) before menu->idkFunc runs!
    g_app_suspended = 1;
    jkGuiRend_bIsSurfaceValid = 0;
    memset(fakeSdlKeys, 0, sizeof(fakeSdlKeys));
    jkGuiRend_WindowHandler(0, WM_KEYFIRST, VK_DELETE, 0, &unused);
    stdControl_LatchSDLKeydown(SDL_SCANCODE_DELETE);

    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_X) == 1,
          "Bug 2B: WM_KEYFIRST VK_DELETE during capture must NOT remove existing DIK_X primary bind");

    menu->idkFunc(menu);
    CHECK(jkGuiKeyboard_bOnceIdk == 0, "Delete tap completes capture");
    CHECK(stdControl_bControlsActive == 0, "Bug 2A: stdControl_bControlsActive restored to 0 once in-game capture ends");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_X) == 1, "Primary DIK_X preserved on Jump");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 1, "Bug 2A+2B: DIK_DELETE bound cleanly on Jump in-game");
    CHECK(menu->paElements[15].bIsVisible == 1 && menu->paElements[16].bIsVisible == 1, "Ok/Cancel restored after capture");
    CHECK(menu->pEscapeKeyShortcutElement == &menu->paElements[16], "Escape shortcut restored after capture");

    // Now test Escape during capture: must cancel ONLY the capture prompt without leaving jkGuiKeyboard!
    jkGuiRend_InvokeClicked(&menu->paElements[13], menu, 0, 0, 0);
    CHECK(jkGuiKeyboard_bOnceIdk == 1 && menu->pEscapeKeyShortcutElement == NULL, "second capture started");
    jkGuiRend_WindowHandler(0, WM_KEYFIRST, VK_ESCAPE, 0, &unused);
    stdControl_LatchSDLKeydown(SDL_SCANCODE_ESCAPE);
    CHECK(menu->lastClicked == 0, "WM_KEYFIRST VK_ESCAPE during capture must not click menu Cancel/Ok");
    menu->idkFunc(menu);
    CHECK(jkGuiKeyboard_bOnceIdk == 0, "DIK_ESCAPE ends capture cleanly");
    CHECK(menu->lastClicked == 0, "menu remains open after Escape cancels capture");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 1 && findBoundKey(INPUT_FUNC_JUMP, DIK_X) == 1,
          "unsaved DIK_DELETE + DIK_X bindings kept after Escape cancels capture");

    jkPlayer_enableProjectileGlow = 0;
    // Click OK to save profile and exit menu.
    return jkGuiRend_InvokeClicked(&menu->paElements[15], menu, 0, 0, 0);
}

// One event and one poll per frame. Simulate both plain and raw pointer lock.
static double mouseFrame(int ms, double x, double y)
{
    Uint64 timestamp = (Uint64)ms * 1000000;
    if (Window_WasmIsLockJump(x, y, timestamp))
        x = y = 0;
    else
        Window_WasmFilterMouseJumps(&x, &y, timestamp);
    Window_WasmFilterMouseSpikes(&x, &y, ms, 10);
    return x;
}

static void test_lock_return(void)
{
    for (lockKind = 1; lockKind <= 2; ++lockKind)
    {
        Window_WasmSeeLock(0, 0);
        sithControl_turnCarry = -1.0;
        sithControl_bTurnedThisUpdate = 1;
        Window_ClearMouseMotion();
        CHECK(sithControl_turnCarry == 0 && !sithControl_bTurnedThisUpdate, "discard a pending turn on flush");
        CHECK(mouseFrame(10, 200, 0) == 0, "suppress first lock jump");
        CHECK(mouseFrame(110, -0.25, 0) == -0.25, "use the intervening fraction immediately");
        CHECK(mouseFrame(120, -200, 0) == 0 && mouseFrame(130, -55, 0) == -55,
              "a flick must not bring the cursor's return back with it");
        Window_ClearMouseMotion();
        CHECK(mouseFrame(200, -200, 0) == 0 && mouseFrame(210, -55, 0) == -255,
              "keep a real flick after the pair was consumed");

        Window_WasmSeeLock(0, 0);
        Window_ClearMouseMotion();
        mouseFrame(10, 200, 0);
        mouseFrame(110, 0.25, -0.25);
        mouseFrame(120, -0.25, 0.25);
        CHECK(mouseFrame(130, -200, 0) == 0 && mouseFrame(140, -55, 0) == -255,
              "one pixel of travel disarms the return check even if it cancels");

        Window_WasmSeeLock(0, 0);
        Window_ClearMouseMotion();
        mouseFrame(10, 200, 0);
        mouseFrame(110, -0.25, 0);
        CHECK(mouseFrame(120, -175, 0) == 0 && mouseFrame(130, -55, 0) == -230,
              "leave a similar but different flick alone");

        Window_WasmSeeLock(0, 0);
        Window_ClearMouseMotion();
        mouseFrame(10, 200, 0);
        mouseFrame(500, -0.25, 0);
        CHECK(mouseFrame(510, -200, 0) == 0 && mouseFrame(520, -55, 0) == -255,
              "a fraction cannot extend the 500 ms deadline");

        Window_ClearMouseMotion();
        mouseFrame(600, 200, 0);
        Window_ClearMouseMotion();
        CHECK(mouseFrame(610, 55, 0) == 55, "discard a held frame on flush");
        mouseFrame(620, -200, 0);
        Window_ClearMouseMotion();
        CHECK(mouseFrame(630, -55, 0) == -55, "discard a held event on flush");
    }
    lockKind = 0;
    Window_WasmSeeLock(0, 0);
    Window_ClearMouseMotion();
}

static void test_flush_fractional_mouse_motion(void)
{
    Window_lastXRel = 0.25;
    Window_lastYRel = -0.5;
    stdControl_aAxisStates[AXIS_MOUSE_X] = -0.125;
    stdControl_aAxisStates[AXIS_MOUSE_Y] = 0.75;
    stdControl_Flush();
    CHECK(Window_lastXRel == 0 && Window_lastYRel == 0, "flush clears queued fractional mouse motion");
    CHECK(stdControl_aAxisStates[AXIS_MOUSE_X] == 0 && stdControl_aAxisStates[AXIS_MOUSE_Y] == 0,
          "flush clears sampled mouse motion");
}

static void test_keyboard_delete_and_joystick_tables(void)
{
    // Bug 2C: DIKNumToStr bounds + high key entries (indices >= 148)
    CHECK(!strcmp(jkGuiKeyboard_DIKNumToStr(DIK_DELETE, 0), "DIK_DELETE"), "DIKNumToStr resolves DIK_DELETE");
    CHECK(!strcmp(jkGuiKeyboard_DIKNumToStr(KEY_JOY2_B32, 0), "KEY_JOY2_B32"), "DIKNumToStr resolves index >= 148 (KEY_JOY2_B32)");
    CHECK(!strcmp(jkGuiKeyboard_DIKNumToStr(0xDEADu, 0), "KEY_UNKNOWN"), "DIKNumToStr returns KEY_UNKNOWN safely without OOB");

    // Bug 3B: jkGuiJoystick_aEntries KEY_JOY2_B17..32 flags 0xA10..0xA1F
    int checkedJoy2 = 0;
    size_t numJoyEntries = sizeof(jkGuiJoystick_aEntries) / sizeof(jkGuiJoystick_aEntries[0]);
    for (size_t i = 0; i < numJoyEntries; ++i) {
        int key = jkGuiJoystick_aEntries[i].dikNum;
        if (key >= KEY_JOY2_B17 && key <= KEY_JOY2_B32) {
            int32_t expected = 0xA10 + (key - KEY_JOY2_B17);
            CHECK(jkGuiJoystick_aEntries[i].keybits == expected,
                  "Bug 3B: KEY_JOY2_B%d keybits == 0x%x (got 0x%x)",
                  17 + (key - KEY_JOY2_B17), expected, jkGuiJoystick_aEntries[i].keybits);
            checkedJoy2++;
        }
    }
    CHECK(checkedJoy2 == 16, "verified all 16 KEY_JOY2_B17..32 entries");

    // Bug 2A + 2B: Full in-game MotS jkGuiKeyboard_Show session
    Main_bMotsCompat = 1;
    stdComm_WSRelay_bViewer = 0;
    sithControl_RegisterControlFunctions();
    jkHudInv_InitItems();
    jkPlayer_CreateConf(u"Kyle");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 0, "DIK_DELETE initially unbound");

    // Simulate entering Setup > Controls > Keyboard from an active in-game MotS match:
    // stdControl_bOpen is 1, while jkGui_SetModeMenu deactivated gameplay input (stdControl_bControlsActive = 0).
    stdControl_bOpen = 1;
    stdControl_bControlsActive = 0;
    kbDriverStage = 0;
    currentMenuDriver = keyboardCaptureDriver;
    int ret = jkGuiKeyboard_Show();
    currentMenuDriver = NULL;

    CHECK(ret == 1 && kbDriverStage == 1, "jkGuiKeyboard_Show returned OK");
    CHECK(stdControl_bControlsActive == 0, "stdControl_bControlsActive left at 0 on return to pause menu");

    // Reset bindings in memory and reload Kyle.plr from disk to prove DIK_DELETE + DIK_X persisted!
    sithControl_DefaultInit();
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 0, "DefaultInit cleared DIK_DELETE in memory");
    jkPlayer_enableProjectileGlow = 1;
    CHECK(jkPlayer_ReadConf(u"Kyle") == 1, "ReadConf(Kyle) succeeded");
    CHECK(jkPlayer_enableProjectileGlow == 0, "Kyle profile retained disabled projectile glow");
    CHECK(jkPlayer_enableSaberGlow == 1, "saber glow remains independently enabled");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_X) == 1 && findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 1,
          "Kyle.plr persisted both DIK_X and DIK_DELETE on Jump");
}

// --- Test 2: Bug 1A (OPENJKDF2_RESTART_PATH preserves MotS profile & -motsCompat) ---

static int showNewPlayerCalls = 0;
static int32_t mainQuitDriver(jkGuiMenu *menu)
{
    (void)menu;
    return 12; // Click Quit -> jkGuiMain_ConfirmQuit()
}

static int32_t mainEnterSingleplayerDriver(jkGuiMenu *menu)
{
    // If this is jkGuiPlayer_menuSelect (shown on initial startup), click OK (1);
    // if this is jkGuiMain_menu, click Single Player (10) so jkGuiMain_Show returns cleanly.
    if (menu->paElements[2].type == ELEMENT_LISTBOX)
        return 1;
    return 10;
}

static void test_restart_path_and_confirm_quit_guard(void)
{
    Main_bMotsCompat = 1;
    // Run real first-launch jkGuiMain_Startup() -> jkGuiMain_Show() so jkGuiMain_bIdk becomes 0 naturally
    // with Kyle's DIK_DELETE binding loaded.
    openjkdf2_restartMode = OPENJKDF2_RESTART_NONE;
    g_should_exit = 0;
    jkGuiMain_Startup();
    currentMenuDriver = mainEnterSingleplayerDriver;
    jkGuiMain_Show();
    currentMenuDriver = NULL;
    CHECK(jkPlayer_bHasLoadedSettingsOnce == 1, "settings loaded before mod restart");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 1, "DIK_DELETE bound before mod restart");

    // Simulate main.c triggering OPENJKDF2_RESTART_PATH:
    // 1) jkGuiMain_Shutdown() runs while openjkdf2_restartMode == OPENJKDF2_RESTART_PATH
    // 2) OpenJKDF2_Globals_Reset() / jkPlayer_ResetVars() clears jkPlayer_bHasLoadedSettingsOnce = 0 and resets controls
    // 3) main.c clears openjkdf2_restartMode = OPENJKDF2_RESTART_NONE and calls jkGuiMain_Startup() -> jkGuiMain_Show()
    openjkdf2_restartMode = OPENJKDF2_RESTART_PATH;
    jkGuiMain_Shutdown();
    jkPlayer_ResetVars();
    sithControl_DefaultInit();
    CHECK(jkPlayer_bHasLoadedSettingsOnce == 0, "jkPlayer_bHasLoadedSettingsOnce reset across restart");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 0, "controls reset to defaults before Show reloads profile");

    openjkdf2_restartMode = OPENJKDF2_RESTART_NONE;
    g_should_exit = 0;
    yesNoAnswer = 1;
    jkGuiMain_Startup();
    currentMenuDriver = mainQuitDriver;
    jkGuiMain_Show();
    currentMenuDriver = NULL;

    CHECK(jkPlayer_bHasLoadedSettingsOnce == 1, "Bug 1A: jkGuiMain_Show reloaded Kyle after OPENJKDF2_RESTART_PATH");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 1,
          "Bug 1A: Quit after OPENJKDF2_RESTART_PATH preserved DIK_DELETE instead of overwriting Kyle.plr with defaults");

    // Verify ConfirmQuit guard when settings have NOT been loaded yet: must NOT overwrite Kyle.plr!
    sithControl_DefaultInit();
    jkPlayer_bHasLoadedSettingsOnce = 0;
    g_should_exit = 0;
    CHECK(jkGuiMain_ConfirmQuit() == 1, "ConfirmQuit returned 1");
    CHECK(jkPlayer_ReadConf(u"Kyle") == 1, "Kyle.plr still readable");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 1,
          "Bug 1A: ConfirmQuit with !bHasLoadedSettingsOnce did not overwrite Kyle.plr");

    // Verify main.c argv purge loop preserves -motsCompat on OPENJKDF2_RESTART_PATH, strips on OPENJKDF2_RESTART_DF2.
    char *argvPath[] = { "openjkdf2", "-motsCompat", "-path", "jkmods/sbx" };
    openjkdf2_restartMode = OPENJKDF2_RESTART_PATH;
    test_main_purge_restart_argv(4, argvPath);
    CHECK(!strcmp(argvPath[1], "-motsCompat"), "Bug 1A: main.c keeps -motsCompat across OPENJKDF2_RESTART_PATH");
    CHECK(argvPath[2][0] == 0 && argvPath[3][0] == 0, "main.c strips old -path and value");

    char *argvLauncher[] = { "openjkdf2", "-motsCompat", "-path", "jkmods/sbx" };
    openjkdf2_restartMode = OPENJKDF2_RESTART_DF2;
    test_main_purge_restart_argv(4, argvLauncher);
    CHECK(argvLauncher[1][0] == 0, "main.c strips -motsCompat on OPENJKDF2_RESTART_DF2");
    openjkdf2_restartMode = OPENJKDF2_RESTART_NONE;
}

// --- Test 3: Bug 1B + [UP-6] (jkGuiPlayer selection, Cancel safety, immediate registry save, Force Destruction) ---

static int playerSelectAction = 1;
static int playerForceSelectIdx = -1;
static int observedInitialSelection = -1;

static int32_t playerSelectDriver(jkGuiMenu *menu)
{
    observedInitialSelection = menu->paElements[2].selectedTextEntry;
    if (playerForceSelectIdx >= 0)
        menu->paElements[2].selectedTextEntry = playerForceSelectIdx;
    return playerSelectAction;
}

static void test_player_picker_registry_and_destruction(void)
{
    // Remove Kyle so only Alpha and Zero exist in player/
    stdFileUtil_Deltree("player");
    stdFileUtil_Deltree("persist");
    stdFileUtil_MkDir("persist");

    jkPlayer_CreateConf(u"Alpha");
    jkPlayer_CreateConf(u"Zero");

    // Bug 1B: Even BEFORE jkGui_Shutdown runs, CreateConf("Zero") saved playerShortName in persist/registry.json!
    char regName[32] = {0};
    wuRegistry_GetStr("playerShortName", regName, sizeof(regName), "");
    CHECK(!strcmp(regName, "Zero"), "Bug 1B: CreateConf persisted 'Zero' to registry.json immediately (got '%s')", regName);

    // Simulate switching to Alpha via startup picker (a1 = 1) without calling jkGui_Shutdown:
    // First check that opening ShowNewPlayer(1) highlights "Zero" (not index 0 "Alpha"!).
    int zeroExpectedIdx = -1, alphaIdx = -1;
    {
        stdFileSearch *s = stdFileUtil_NewFind("player", 2, NULL);
        stdFileSearchResult r;
        int idx = 0;
        while (s && stdFileUtil_FindNext(s, &r)) {
            if (r.is_subdirectory && r.fpath[0] != '.') {
                if (!strcasecmp(r.fpath, "Zero")) zeroExpectedIdx = idx;
                if (!strcasecmp(r.fpath, "Alpha")) alphaIdx = idx;
                idx++;
            }
        }
        stdFileUtil_DisposeFind(s);
    }
    CHECK(zeroExpectedIdx >= 0 && alphaIdx >= 0 && zeroExpectedIdx != alphaIdx, "enumerated Alpha and Zero");

    // Ensure Zero is NOT index 0 (if filesystem order put Zero first, select Alpha first so the active profile is index 1!).
    int nonZeroProfileIdx = (zeroExpectedIdx == 1) ? zeroExpectedIdx : alphaIdx;
    const char *nonZeroName = (zeroExpectedIdx == 1) ? "Zero" : "Alpha";
    const char16_t *nonZeroW = (zeroExpectedIdx == 1) ? u"Zero" : u"Alpha";
    int indexZeroProfile = 0;

    CHECK(jkPlayer_ReadConf((char16_t *)nonZeroW) == 1, "selected index-1 profile '%s'", nonZeroName);
    wuRegistry_GetStr("playerShortName", regName, sizeof(regName), "");
    CHECK(!strcmp(regName, nonZeroName), "Bug 1B: ReadConf persisted '%s' to registry.json immediately", nonZeroName);

    // Re-open startup picker (ShowNewPlayer(1)): must highlight index 1 (nonZeroName), NOT reset to 0!
    playerForceSelectIdx = -1;
    playerSelectAction = 1; // OK
    observedInitialSelection = -1;
    currentMenuDriver = playerSelectDriver;
    jkGuiPlayer_ShowNewPlayer(1);
    currentMenuDriver = NULL;
    CHECK(observedInitialSelection == 1,
          "Bug 1B: ShowNewPlayer(1) highlighted saved profile at index 1 (got %d)", observedInitialSelection);

    // Open Choose Player from Main Menu (ShowNewPlayer(0)), highlight index 0, then click Cancel (-1):
    // Must keep nonZeroName instead of switching to index 0!
    playerForceSelectIdx = indexZeroProfile;
    playerSelectAction = -1; // Cancel
    currentMenuDriver = playerSelectDriver;
    jkGuiPlayer_ShowNewPlayer(0);
    currentMenuDriver = NULL;

    char activeAfterCancel[32] = {0};
    stdString_WcharToChar(activeAfterCancel, jkPlayer_playerShortName, sizeof(activeAfterCancel) - 1);
    CHECK(!strcmp(activeAfterCancel, nonZeroName),
          "Bug 1B: Cancel in Choose Player preserved '%s' instead of switching to index 0 (got '%s')",
          nonZeroName, activeAfterCancel);

    // Verify jkGui_Shutdown does NOT clobber registry.json when settings were never loaded / name is empty.
    jkPlayer_bHasLoadedSettingsOnce = 0;
    jkPlayer_playerShortName[0] = 0;
    jkGui_Shutdown();
    wuRegistry_GetStr("playerShortName", regName, sizeof(regName), "");
    CHECK(!strcmp(regName, nonZeroName), "jkGui_Shutdown with empty name kept '%s' in registry.json", nonZeroName);

    // Restore active profile state
    jkPlayer_ReadConf((char16_t *)nonZeroW);

    // [UP-6]: jkPlayer_DisallowOtherSide includes SITHBIN_F_DESTRUCTION (<= SITHBIN_F_DESTRUCTION)
    Main_bMotsCompat = 0;
    memset(invAvailable, 0xFF, sizeof(invAvailable));
    testStarsAlign = -50.0f; // Dark side
    jkPlayer_DisallowOtherSide(7);
    CHECK(invAvailable[SITHBIN_F_DESTRUCTION] == 1, "[UP-6]: Dark Jedi rank 7 unlocks SITHBIN_F_DESTRUCTION");
    CHECK(invAvailable[SITHBIN_F_ABSORB] == 0, "[UP-6]: Dark Jedi rank 7 disallows Light side SITHBIN_F_ABSORB");

    memset(invAvailable, 0xFF, sizeof(invAvailable));
    testStarsAlign = 50.0f; // Light side
    jkPlayer_DisallowOtherSide(7);
    CHECK(invAvailable[SITHBIN_F_DESTRUCTION] == 0, "[UP-6]: Light Jedi rank 7 disallows Dark side SITHBIN_F_DESTRUCTION");
    CHECK(invAvailable[SITHBIN_F_ABSORB] == 1, "[UP-6]: Light Jedi rank 7 unlocks Light side SITHBIN_F_ABSORB");
    Main_bMotsCompat = 1;
}

// --- Test 4: Bug 1C (Main_StartupViewer preserves ACTIVATE0..31 Force binds & never writes Viewer.plr / registry) ---

static void test_startup_viewer_force_hotkeys_and_readonly(void)
{
    Main_bMotsCompat = 1;
    stdComm_WSRelay_bViewer = 0;
    sithControl_RegisterControlFunctions();
    jkHudInv_InitItems();
    jkPlayer_ReadConf(u"Zero");

    // Bind Force/inventory hotkeys ACTIVATE0 (42), ACTIVATE5 (47), and ACTIVATE31 (73) and save Zero.plr.
    CHECK(sithControl_BindControl(INPUT_FUNC_ACTIVATE0, DIK_F1, 0) != NULL, "bound ACTIVATE0 to DIK_F1");
    CHECK(sithControl_BindControl(INPUT_FUNC_ACTIVATE5, DIK_F2, 0) != NULL, "bound ACTIVATE5 to DIK_F2");
    CHECK(sithControl_BindControl(INPUT_FUNC_ACTIVATE31, DIK_F8, 0) != NULL, "bound ACTIVATE31 to DIK_F8");
    jkPlayer_WriteConf(u"Zero");

    // Simulate a fresh spectator boot BEFORE jkHudInv_InitItems has run:
    // sithControl_inputFuncToControlType only has base functions registered, ACTIVATE0..31 are 0!
    memset(sithControl_inputFuncToControlType, 0, sizeof(sithControl_inputFuncToControlType));
    sithControl_RegisterControlFunctions();
    sithControl_Reset();
    CHECK(sithControl_inputFuncToControlType[INPUT_FUNC_ACTIVATE0] == 0, "ACTIVATE0 unregistered before Main_StartupViewer");

    stdComm_WSRelay_bViewer = 1;
    jkPlayer_bHasLoadedSettingsOnce = 0;
    stdString_SafeWStrCopy(jkPlayer_playerShortName, u"Zero", 32);
    viewerOpenResult = 1;

    CHECK(Main_StartupViewer() == 1, "Main_StartupViewer succeeded");
    CHECK(findBoundKey(INPUT_FUNC_ACTIVATE0, DIK_F1) == 1, "Bug 1C: Spectator loaded ACTIVATE0 (DIK_F1)");
    CHECK(findBoundKey(INPUT_FUNC_ACTIVATE5, DIK_F2) == 1, "Bug 1C: Spectator loaded ACTIVATE5 (DIK_F2)");
    CHECK(findBoundKey(INPUT_FUNC_ACTIVATE31, DIK_F8) == 1, "Bug 1C: Spectator loaded ACTIVATE31 (DIK_F8)");
    CHECK(jkPlayer_bHasLoadedSettingsOnce == 0,
          "Bug 1C: Main_StartupViewer leaves jkPlayer_bHasLoadedSettingsOnce == 0 so shutdown never writes .plr");
    CHECK(!util_FileExistsLowLevel("player/Viewer/Viewer.plr"), "Bug 1C: Viewer.plr never created");

    // Verify Zero.plr on disk STILL has ACTIVATE0..31 untouched!
    stdComm_WSRelay_bViewer = 0;
    sithControl_DefaultInit();
    CHECK(jkPlayer_ReadConf(u"Zero") == 1, "Zero.plr re-read after spectator session");
    CHECK(findBoundKey(INPUT_FUNC_ACTIVATE0, DIK_F1) == 1 &&
          findBoundKey(INPUT_FUNC_ACTIVATE5, DIK_F2) == 1 &&
          findBoundKey(INPUT_FUNC_ACTIVATE31, DIK_F8) == 1,
          "Bug 1C: Zero.plr on disk kept all Force/item ACTIVATE0..31 hotkeys after spectating");

    // Also test spectator mode in a completely fresh browser with NO profiles and NO registry.json!
    stdFileUtil_Deltree("player");
    stdFileUtil_Deltree("persist");
    jkPlayer_playerShortName[0] = 0;
    jkPlayer_bHasLoadedSettingsOnce = 0;
    stdComm_WSRelay_bViewer = 1;
    CHECK(Main_StartupViewer() == 1, "Main_StartupViewer succeeded with zero saved profiles");
    CHECK(!util_FileExistsLowLevel("persist/registry.json"),
          "Bug 1C: Fresh spectator session does not create persist/registry.json with 'Viewer'");
    CHECK(!util_FileExistsLowLevel("player/Viewer/Viewer.plr"),
          "Bug 1C: Fresh spectator session does not create player/Viewer/Viewer.plr");
    stdComm_WSRelay_bViewer = 0;
}

// --- Test 5: [FS-1] + Bugs 1E, 1F, 3A (POSIX root search, .gob vs .goo, casepath, .ctm/.ctl save/load/delete) ---

static int cslMode = 0; // 0: save, 1: load, 2: delete
static int cslSelectIdx = 0;
static const char16_t *cslSaveName = u"My MotS Set";
static int cslDeleteClickedOnce = 0;

static int32_t cslDriver(jkGuiMenu *menu)
{
    if (cslMode == 0) {
        // Type set name into element 2's wstr buffer and click OK (element 5 -> hoverId 1)
        char16_t *buf = (char16_t *)menu->paElements[2].wstr;
        _wcscpy(buf, cslSaveName);
        return 1;
    } else if (cslMode == 1) {
        menu->paElements[4].selectedTextEntry = cslSelectIdx;
        return 1;
    } else {
        if (!cslDeleteClickedOnce) {
            cslDeleteClickedOnce = 1;
            menu->paElements[4].selectedTextEntry = cslSelectIdx;
            yesNoAnswer = 1;
            jkGuiRend_InvokeClicked(&menu->paElements[7], menu, 0, 0, 0);
        }
        return -1;
    }
}

static int inspectTotalSets = 0;
static int inspectCustomIdx = -1;
static int inspectSidewinderIdx = -1;

static int32_t inspectAndLoadDriver(jkGuiMenu *menu)
{
    inspectTotalSets = 0;
    inspectCustomIdx = -1;
    inspectSidewinderIdx = -1;
    for (int i = 0; menu->paElements[4].unistr && menu->paElements[4].unistr[i].str; ++i) {
        const char16_t *s = menu->paElements[4].unistr[i].str;
        if (!__wcscmp(s, u"Custom MotS Delete")) inspectCustomIdx = i;
        if (!__wcscmp(s, u"MS Sidewinder")) inspectSidewinderIdx = i;
        inspectTotalSets++;
    }
    menu->paElements[4].selectedTextEntry = inspectCustomIdx >= 0 ? inspectCustomIdx : 0;
    return 1;
}

static void writeDummyControlSet(const char *path, const char16_t *title, int bindKey)
{
    jkGuiControlInfoHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.version = 1;
    _wcscpy(hdr.wstr, title);
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    fwrite(&hdr, sizeof(hdr), 1, fp);
    fprintf(fp, "flags 0x4\nbind 0 %d 0x4\nend\n", bindKey);
    fclose(fp);
}

static void test_posix_search_gob_goo_casepath_and_ctm(void)
{
    // [FS-1]: Root/empty path search must not underflow tmp[strlen(tmp)-1] under ASAN!
    stdFileUtil_MkDir("rootcheck");
    stdFileSearch *rootSearch = stdFileUtil_NewFind("", 2, NULL);
    stdFileSearchResult sr;
    int sawSomething = 0;
    while (rootSearch && stdFileUtil_FindNext(rootSearch, &sr)) {
        if (!strcmp(sr.fpath, "rootcheck")) sawSomething = 1;
    }
    stdFileUtil_DisposeFind(rootSearch);
    CHECK(sawSomething == 1, "[FS-1]: stdFileUtil_NewFind(\"\", 2, NULL) safely enumerates cwd without buffer underflow");

    stdFileSearch *dotSearch = stdFileUtil_NewFind(".", 3, "*");
    sawSomething = 0;
    while (dotSearch && stdFileUtil_FindNext(dotSearch, &sr)) {
        if (!strcmp(sr.fpath, "rootcheck")) sawSomething = 1;
    }
    stdFileUtil_DisposeFind(dotSearch);
    CHECK(sawSomething == 1, "[FS-1]: stdFileUtil_NewFind(\".\", 3, \"*\") safely enumerates cwd");

    // Bug 1F / [FS-1]: Strict .gob vs .goo separation in a mixed JK+MotS directory!
    stdFileUtil_MkDir("mixed_res");
    fclose(fopen("mixed_res/res2.gob", "wb"));
    fclose(fopen("mixed_res/JKMRES.GOO", "wb"));
    fclose(fopen("mixed_res/extra.gob2", "wb"));

    int gobCount = 0, gooCount = 0;
    char gobName[64] = {0}, gooName[64] = {0};
    stdFileSearch *sGob = stdFileUtil_NewFind("mixed_res", 3, "gob");
    while (sGob && stdFileUtil_FindNext(sGob, &sr)) {
        gobCount++;
        stdString_SafeStrCopy(gobName, sr.fpath, sizeof(gobName));
    }
    stdFileUtil_DisposeFind(sGob);

    stdFileSearch *sGoo = stdFileUtil_NewFind("mixed_res", 3, "goo");
    while (sGoo && stdFileUtil_FindNext(sGoo, &sr)) {
        gooCount++;
        stdString_SafeStrCopy(gooName, sr.fpath, sizeof(gooName));
    }
    stdFileUtil_DisposeFind(sGoo);
    CHECK(gobCount == 1 && !strcmp(gobName, "res2.gob"), ".gob search matched ONLY res2.gob (count=%d, name=%s)", gobCount, gobName);
    CHECK(gooCount == 1 && !strcmp(gooName, "JKMRES.GOO"), ".goo search matched ONLY JKMRES.GOO (count=%d, name=%s)", gooCount, gooName);

    // POSIX casepath resolution in stdFnames_MakePath3, stdJSON, stdFileUtil_DelFile, and stdFileUtil_Deltree!
    stdFileUtil_MkDir("Player");
    stdFileUtil_MkDir("Player/MixedCaseHero");
    char jsonPath[256] = {0};
    stdFnames_MakePath3(jsonPath, sizeof(jsonPath), "player", "mixedcasehero", "openjkdf2.json");
    stdJSON_SaveInt(jsonPath, "fov", 105);
    CHECK(util_FileExistsLowLevel("Player/MixedCaseHero/openjkdf2.json"),
          "stdFnames_MakePath3 + stdJSON_SaveInt resolved uppercase Player/MixedCaseHero directory");
    CHECK(stdJSON_GetInt("player\\mixedcasehero\\openjkdf2.json", "fov", 90) == 105,
          "stdJSON_GetInt resolved backslash + lowercase path on POSIX");
    CHECK(stdFileUtil_DelFile("player/mixedcasehero/OPENJKDF2.JSON") == 1 &&
          !util_FileExistsLowLevel("Player/MixedCaseHero/openjkdf2.json"),
          "stdFileUtil_DelFile resolved case-mismatched file path");
    CHECK(stdFileUtil_Deltree("player/mixedcasehero") == 1 &&
          access("Player/MixedCaseHero", F_OK) != 0,
          "stdFileUtil_Deltree resolved case-mismatched directory path");

    // Bug 3A + 1E: jkGuiControlSaveLoad .ctm saving in MotS, .ctm + legacy .ctl enumeration, and uppercase .CTM delete!
    stdFileUtil_Deltree("controls");
    stdFileUtil_MkDir("controls");
    writeDummyControlSet("controls/MS SIDEWINDER.CTM", u"MS Sidewinder", DIK_F5);
    writeDummyControlSet("controls/legacy_binds.ctl", u"Legacy JK Binds", DIK_F6);

    Main_bMotsCompat = 1;
    sithControl_DefaultInit();
    sithControl_BindControl(INPUT_FUNC_JUMP, DIK_DELETE, 0);

    // Save a new MotS control set: must write controls/set0000.ctm (NOT .ctl!)
    cslMode = 0;
    cslSaveName = u"Custom MotS Delete";
    currentMenuDriver = cslDriver;
    jkGuiControlSaveLoad_Write(1);
    currentMenuDriver = NULL;

    CHECK(util_FileExistsLowLevel("controls/set0000.ctm"), "Bug 3A: MotS saved controls/set0000.ctm");
    CHECK(!util_FileExistsLowLevel("controls/set0000.ctl"), "Bug 3A: MotS did NOT write .ctl");

    // Clear DIK_DELETE in memory, then load set0000.ctm via jkGuiControlSaveLoad_Write(0)!
    // Also verify all 3 sets (MS SIDEWINDER.CTM, set0000.ctm, legacy_binds.ctl) are listed!
    sithControl_DefaultInit();
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 0, "cleared DIK_DELETE before loading .ctm");

    currentMenuDriver = inspectAndLoadDriver;
    jkGuiControlSaveLoad_Write(0);
    currentMenuDriver = NULL;

    CHECK(inspectTotalSets == 3, "Bug 3A: MotS Control Load listed all 3 sets (.CTM + .ctm + legacy .ctl), got %d", inspectTotalSets);
    CHECK(inspectCustomIdx >= 0 && inspectSidewinderIdx >= 0, "found both Custom MotS Delete and uppercase MS Sidewinder");
    CHECK(findBoundKey(INPUT_FUNC_JUMP, DIK_DELETE) == 1, "Bug 3A: loaded DIK_DELETE from controls/set0000.ctm");

    // Delete uppercase retail "MS SIDEWINDER.CTM" via ConfirmDelete!
    cslMode = 2;
    cslSelectIdx = inspectSidewinderIdx;
    cslDeleteClickedOnce = 0;
    currentMenuDriver = cslDriver;
    jkGuiControlSaveLoad_Write(0);
    currentMenuDriver = NULL;

    CHECK(!util_FileExistsLowLevel("controls/MS SIDEWINDER.CTM"),
          "Bug 3A: ConfirmDelete removed uppercase controls/MS SIDEWINDER.CTM on POSIX");
    CHECK(util_FileExistsLowLevel("controls/set0000.ctm") && util_FileExistsLowLevel("controls/legacy_binds.ctl"),
          "other control sets untouched after delete");
}

int main(void)
{
    memset(&hs, 0, sizeof(hs));
    hs.alloc = testAlloc;
    hs.free = testFree;
    hs.realloc = testRealloc;
    hs.fileOpen = testFileOpen;
    hs.fileClose = testFileClose;
    hs.fileRead = testFileRead;
    hs.fileWrite = testFileWrite;
    hs.fileGets = testFileGets;
    hs.fileEof = testFileEof;
    hs.fseek = testFseek;
    hs.ftell = testFtell;
    pHS = &hs;
    pLowLevelHS = &hs;
    std_g_pHS = &hs;
    jkGuiRend_elementHandlers[ELEMENT_TEXTBUTTON].fnClickHandler = plainButtonClick;
    jkGuiRend_elementHandlers[ELEMENT_PICBUTTON].fnClickHandler = plainButtonClick;

    for (int i = 0; i < 16; ++i) jkGui_stdFonts[i] = &dummyFonts[i];
    for (int i = 0; i < 0x27; ++i) jkGui_stdBitmaps[i] = &dummyBitmap;
    stdDisplay_pCurDevice = &dummyVideoDev;

    mkdir("/tmp/mots_controls_test", 0777);
    assert(chdir("/tmp/mots_controls_test") == 0);
    stdFileUtil_MkDir("persist");
    stdFileUtil_MkDir("player");
    stdFileUtil_MkDir("controls");

    jkGuiKeyboard_Startup();
    jkGuiPlayer_Startup();
    jkGuiControlSaveLoad_Startup();

    test_lock_return();
    test_flush_fractional_mouse_motion();
    test_keyboard_delete_and_joystick_tables();
    test_restart_path_and_confirm_quit_guard();
    test_player_picker_registry_and_destruction();
    test_startup_viewer_force_hotkeys_and_readonly();
    test_posix_search_gob_goo_casepath_and_ctm();

    if (failures) {
        printf("FAILED: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("ok   all %d MotS controls, persistence, spectator & POSIX checks passed (ASAN clean)\n", checks);
    return 0;
}
