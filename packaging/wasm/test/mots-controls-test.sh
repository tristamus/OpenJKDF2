#!/bin/sh
# Builds and runs mots-controls-test.c under Emscripten + Node + AddressSanitizer,
# exercising the real C/C++ implementations of:
#   -jkGUIKeyboard.c / jkGUIJoystick.c / SDL2 stdControl latch & shortcut isolation (Bugs 2A, 2B, 2C, 3B)
#   -jkGUIMain.c / main.c OPENJKDF2_RESTART_PATH profile & -motsCompat preservation (Bug 1A)
#   -jkGUIPlayer.c / jkGUI.c / jkPlayer.c / wuRegistry persistence & [UP-6] (Bug 1B)
#   -Main.c Main_StartupViewer / Main_StartupDedicated ACTIVATE0..31 & read-only spectator (Bug 1C)
#   -stdFileUtil.c / stdFnames.c / stdJSON.cpp / jkGUIControlSaveLoad.c ([FS-1], Bugs 1E, 1F, 3A)
#
# Usage:
#   sh packaging/wasm/test/mots-controls-test.sh [wasm_build_dir]
set -eu

top=$(cd "$(dirname "$0")/../../.." && pwd)
build=${1:-$top/build_emcc}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

cut_function() {
    awk -v prefix="$1" '
        index($0, prefix) == 1 && $0 !~ /;[[:space:]]*$/ { matches++; active=1 }
        active { print }
        active && /^}/ { active=0 }
        END { if (matches != 1 || active) exit 1 }
    ' "$2" || { echo "Missing or ambiguous definition: $1 in $2" >&2; exit 1; }
}

cut_range() {
    awk -v start_pat="$1" -v end_pat="$2" '
        !active && index($0, start_pat) == 1 { matches++; active=1 }
        active { print }
        active && index($0, end_pat) == 1 { active=0 }
        END { if (matches != 1 || active) exit 1 }
    ' "$3" || { echo "Missing or ambiguous range: $1 .. $2 in $3" >&2; exit 1; }
}

{
    echo '// --- Extracted from src/Gui/jkGUIRend.c ---'
    cut_function 'int jkGuiRend_IsEscapeKeyClick(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'void jkGuiRend_ElementSetClickShortcutScancode(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'void jkGuiRend_MenuSetReturnKeyShortcutElement(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'void jkGuiRend_MenuSetEscapeKeyShortcutElement(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'int32_t jkGuiRend_DarrayNewStr(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'int32_t jkGuiRend_DarrayReallocStr(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'void jkGuiRend_SetClickableString(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'char16_t* jkGuiRend_GetString(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'intptr_t jkGuiRend_GetId(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'jkGuiStringEntry* jkGuiRend_GetStringEntry(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'void jkGuiRend_DarrayFree(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'void jkGuiRend_DarrayFreeEntry(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'int32_t jkGuiRend_InvokeEvent(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'int32_t jkGuiRend_InvokeClicked(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'void jkGuiRend_SetVisibleAndDraw(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'int jkGuiRend_ClickSound(' "$top/src/Gui/jkGUIRend.c"
    cut_function 'int jkGuiRend_WindowHandler(' "$top/src/Gui/jkGUIRend.c"

    echo '// --- Extracted from src/Platform/SDL2/stdControl.c ---'
    cut_range 'const uint8_t stdControl_aSdlToDik[256] =' '};' "$top/src/Platform/SDL2/stdControl.c"
    echo 'uint8_t stdControl_aDebounce[256];'
    echo 'int stdControl_bControllerEscapeKey = 0;'
    echo 'int stdControl_bControllerEscapeKey_last = 0;'
    cut_function 'void stdControl_SetSDLKeydown(' "$top/src/Platform/SDL2/stdControl.c"
    echo 'static uint8_t stdControl_aKeyLatch[256];'
    echo 'static int stdControl_mouseLatch = 0;'
    cut_function 'static void stdControl_ClearLatches(' "$top/src/Platform/SDL2/stdControl.c"
    cut_function 'void stdControl_LatchSDLKeydown(' "$top/src/Platform/SDL2/stdControl.c"
    cut_function 'void stdControl_IgnoreHeldKeys(' "$top/src/Platform/SDL2/stdControl.c"
    cut_range 'void stdControl_ReadControls()' '    // HACK: ehh' "$top/src/Platform/SDL2/stdControl.c"
    echo '}'
    # Keep the real lock, event and frame filters. Stub only the browser queries.
    cut_range '#define WINDOW_WASM_LOCK_SETTLE_MS' 'static int Window_wasmSpikeKeptLogged =' "$top/src/Win95/Window.c" > "$out/mouse.inc"
    sed '/^EM_JS(/,/^});/d' "$out/mouse.inc"
    cut_function 'void Window_WasmResetMouseSpikes(' "$top/src/Win95/Window.c"
    cut_function 'void Window_WasmFilterMouseSpikes(' "$top/src/Win95/Window.c"
    echo 'void sithControl_ClearPendingTurn(void);'
    cut_function 'void Window_ClearMouseMotion(' "$top/src/Win95/Window.c"
    cut_function 'void stdControl_Flush(' "$top/src/Platform/SDL2/stdControl.c"

    echo '// --- Extracted from src/Devices/sithControl.c ---'
    echo 'static flex_t sithControl_turnCarry = 0.0;'
    echo 'static int sithControl_bTurnedThisUpdate = 0;'
    echo 'static int sithControl_bTurnVetoed = 0;'
    echo 'static SithThing* sithControl_turnPlayer;'
    echo 'static int sithControl_ownsYaw;'
    echo 'static uint32_t sithControl_turnSignature, sithControl_turnIndex;'
    echo 'static flex_t sithControl_keyYawWritten;'
    cut_function 'static const char *sithControl_aFunctionStrs[' "$top/src/Devices/sithControl.c"
    cut_function 'int sithControl_IsOpen(' "$top/src/Devices/sithControl.c"
    cut_function 'int sithControl_Open(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_Close(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_ClearPendingTurn(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_RegisterAxisFunction(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_Reset(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_RegisterControlFunctions(' "$top/src/Devices/sithControl.c"
    cut_function 'stdControlKeyInfoEntry* sithControl_BindControl(' "$top/src/Devices/sithControl.c"
    cut_function 'stdControlKeyInfoEntry* sithControl_BindAxis(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_UnbindFunctionIndex(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_UnbindControl(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_FixNumpadTurn(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_DefaultHelper(' "$top/src/Devices/sithControl.c"
    cut_function 'static void sithControl_DefaultDuelBinding(' "$top/src/Devices/sithControl.c"
    cut_function 'int sithControl_ReadConf(' "$top/src/Devices/sithControl.c"
    cut_function 'int sithControl_WriteConf(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_RegisterKeyboardBindings(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_RegisterMouseBindings(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_MapDefaultsJoystick(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_DefaultInit(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_RegisterKeyFunction(' "$top/src/Devices/sithControl.c"
    cut_function 'stdControlKeyInfo* sithControl_EnumBindings(' "$top/src/Devices/sithControl.c"
    cut_function 'void sithControl_RebindKeyboard(' "$top/src/Devices/sithControl.c"
    cut_function 'int sithControl_IsKeyBound(' "$top/src/Devices/sithControl.c"

    echo '// --- Extracted from src/Gui/jkGUIJoystick.c ---'
    echo '#define JKGUIJOYSTICK_NUM_ENTRIES (JK_JOYSTICK_AXIS_STRIDE + JK_JOYSTICK_AXIS_STRIDE + JK_JOYSTICK_BUTTON_STRIDE + JK_JOYSTICK_EXT_BUTTON_STRIDE + JK_JOYSTICK_BUTTON_STRIDE + JK_JOYSTICK_EXT_BUTTON_STRIDE)'
    cut_range 'static jkGuiJoystickEntry jkGuiJoystick_aEntries[' '};' "$top/src/Gui/jkGUIJoystick.c"

    echo '// --- Extracted from src/World/jkPlayer.c ---'
    cut_function 'void jkPlayer_ResetVars(' "$top/src/World/jkPlayer.c"
    cut_function 'int jkPlayer_VerifyWcharName(' "$top/src/World/jkPlayer.c"
    cut_function 'int jkPlayer_VerifyCharName(' "$top/src/World/jkPlayer.c"
    cut_function 'const char* jkPlayer_SkipLinePrefix(' "$top/src/World/jkPlayer.c"
    cut_function 'void jkPlayer_ParseLegacyExt(' "$top/src/World/jkPlayer.c"
    cut_function 'void jkPlayer_WriteConf(' "$top/src/World/jkPlayer.c"
    cut_function 'int jkPlayer_ReadConf(' "$top/src/World/jkPlayer.c"
    cut_function 'void jkPlayer_CreateConf(' "$top/src/World/jkPlayer.c"
    cut_function 'void jkPlayer_DisallowOtherSide(' "$top/src/World/jkPlayer.c"

    echo '// --- Extracted from src/Gui/jkGUI.c ---'
    echo '#define JKGUI_NUM_FONTS (15)'
    echo 'static int jkGui_bInitialized = 0;'
    cut_function 'void jkGui_Shutdown(' "$top/src/Gui/jkGUI.c"

    echo '// --- Extracted from src/Main/Main.c ---'
    cut_function 'static void Main_ViewerFirstPlayer(' "$top/src/Main/Main.c"
    cut_function 'static int Main_StartupViewer(' "$top/src/Main/Main.c"

    echo '// --- Extracted from src/main.c ---'
    echo 'static void test_main_purge_restart_argv(int argc, char **argv) {'
    cut_range '        if (openjkdf2_restartMode != OPENJKDF2_RESTART_NONE) {' '            // Scenario: User has an existing JK.EXE/JKM.EXE' "$top/src/main.c"
    echo '        }'
    echo '}'
} > "$out/extracted.inc"

CXX_FLAGS="-O1 -gsource-map -fshort-wchar -fno-builtin-wcslen -fno-exceptions -Wall -Wno-unused-variable -Wno-unused-function -Wno-parentheses -Wno-missing-braces -fsanitize=address"
COMMON_DEFS="-DARCH_WASM -DLINUX -DLINUX_TMP -DNO_JK_MMAP -DPLATFORM_POSIX -DPLATFORM_WSRELAY -DQOL_IMPROVEMENTS -DSDL2_RENDER -DSTDSOUND_OPENAL -DTARGET_CAN_JKGM"
INCLUDES="-I$out -I$top/src -I$top/src/external/fcaseopen -I$build/generated -I$top/3rdparty/json/include"

emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$build/generated/globals.c" -o "$out/globals.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/main_globals.c" -o "$out/main_globals.o"
emcc -std=gnu11 -DOPENJKDF2_MAJOR_VERSION=0 -DOPENJKDF2_MINOR_VERSION=9 -DOPENJKDF2_PATCH_VERSION=9 -DOPENJKDF2_RELEASE_VERSION_STRING_U='u"test"' -DOPENJKDF2_RELEASE_COMMIT_SHORT_U='u"test"' -DOPENJKDF2_RELEASE_COMMIT_U='u"test"' -DOPENJKDF2_RELEASE_VERSION_STRING='"test"' -DOPENJKDF2_RELEASE_COMMIT_SHORT='"test"' -DOPENJKDF2_RELEASE_COMMIT='"test"' $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/version.c" -o "$out/version.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/jk.c" -o "$out/jk.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/General/stdFileUtil.c" -o "$out/stdFileUtil.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/General/stdFnames.c" -o "$out/stdFnames.o"
em++ -std=gnu++17 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/General/stdJSON.cpp" -o "$out/stdJSON.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/Platform/Posix/wuRegistry.c" -o "$out/wuRegistry.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/external/fcaseopen/fcaseopen.c" -o "$out/fcaseopen.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/General/Darray.c" -o "$out/Darray.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/General/stdString.c" -o "$out/stdString.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/General/stdConffile.c" -o "$out/stdConffile.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/Platform/Common/stdControl.c" -o "$out/stdControlCommon.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/Gui/jkGUIKeyboard.c" -o "$out/jkGUIKeyboard.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/Gui/jkGUIControlSaveLoad.c" -o "$out/jkGUIControlSaveLoad.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/Gui/jkGUIPlayer.c" -o "$out/jkGUIPlayer.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/Gui/jkGUIMain.c" -o "$out/jkGUIMain.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/wprintf.c" -o "$out/wprintf.o"
emcc -std=gnu11 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/src/Platform/SDL2/stdMouseSpikes.c" -o "$out/stdMouseSpikes.o"
emcc -std=gnu11 -sUSE_SDL=3 $CXX_FLAGS $COMMON_DEFS $INCLUDES -c "$top/packaging/wasm/test/mots-controls-test.c" -o "$out/mots-controls-test.o"

em++ $CXX_FLAGS -sALLOW_MEMORY_GROWTH=1 -sENVIRONMENT=node -sEXIT_RUNTIME=1 \
    "$out/globals.o" "$out/main_globals.o" "$out/version.o" "$out/jk.o" \
    "$out/stdFileUtil.o" "$out/stdFnames.o" "$out/stdJSON.o" "$out/wuRegistry.o" \
    "$out/fcaseopen.o" "$out/Darray.o" "$out/stdString.o" "$out/stdConffile.o" \
    "$out/stdControlCommon.o" "$out/jkGUIKeyboard.o" "$out/jkGUIControlSaveLoad.o" \
    "$out/jkGUIPlayer.o" "$out/jkGUIMain.o" "$out/wprintf.o" "$out/stdMouseSpikes.o" "$out/mots-controls-test.o" \
    -o "$out/mots-controls-test.js"

node "$out/mots-controls-test.js"
