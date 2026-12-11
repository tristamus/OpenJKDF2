#!/bin/sh
# Builds and runs ghost-items-test.c directly against the tree's production
# item, collision, sync-queue and DSS thing functions cut out of src/.
#
#   sh packaging/wasm/test/ghost-items-test.sh
set -eu

top=$(cd "$(dirname "$0")/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

touch "$out/globals.h"

python3 - "$top/src" "$out" <<'PY'
import pathlib
import re
import sys

src = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])


def read_src(rel):
    return (src / rel).read_text(encoding="utf-8")


def extract_func(text, header_prefix, optional=False):
    idx = -1
    pos = 0
    while True:
        cand = text.find(header_prefix, pos)
        if cand < 0:
            break
        line_start = text.rfind("\n", 0, cand) + 1
        if text[line_start:cand].strip() == "":
            semi = text.find(";", cand)
            brace = text.find("{", cand)
            if brace != -1 and (semi == -1 or brace < semi):
                idx = line_start
                break
        pos = cand + 1
    if idx < 0:
        if optional:
            return ""
        raise RuntimeError(f"Function not found: {header_prefix}")

    indent = text[idx:cand]
    end_pat = re.compile(r"^" + re.escape(indent) + r"\}", re.MULTILINE)
    m = end_pat.search(text, idx)
    if not m:
        raise RuntimeError(f"Closing brace not found for: {header_prefix}")
    return text[idx : m.end()]


dssthing = read_src("Dss/sithDSSThing.c")
item = read_src("World/sithItem.c")
thing = read_src("World/sithThing.c")
collision = read_src("Engine/sithCollision.c")
tpl = read_src("World/sithTemplate.c")
cog = read_src("Cog/sithCog.c")
player = read_src("Gameplay/sithPlayer.c")

parts = [
    extract_func(tpl, "SithThing* sithTemplate_GetTemplateByIndex("),
    extract_func(cog, "sithCog* sithCog_GetCogByIndex("),
    "#ifdef PLATFORM_WSRELAY\n" + extract_func(dssthing, "static int sithDSSThing_DuelOwner(") + "\n#endif",
    extract_func(dssthing, "static int sithDSSThing_RemovedGuidOp(", optional=True),
    dssthing[dssthing.index("typedef struct sithPendingTake"):dssthing.index("void sithDSSThing_ResetRemovedGuids(")],
    extract_func(player, "uint32_t sithPlayer_GetPlayerNum("),
    extract_func(dssthing, "void sithDSSThing_ResetRemovedGuids(", optional=True),
    extract_func(dssthing, "void sithDSSThing_ForgetRemovedGuidsForSlot(", optional=True),
    extract_func(dssthing, "static void sithDSSThing_ExtractSentAngles("),
    extract_func(dssthing, "void sithDSSThing_Pos("),
    extract_func(dssthing, "void sithDSSThing_UpdateState("),
    extract_func(dssthing, "int sithDSSThing_ProcessStateUpdate("),
    extract_func(dssthing, "int sithDSSThing_ProcessFullDescription("),
    extract_func(dssthing, "void sithDSSThing_Take("),
    extract_func(dssthing, "int sithDSSThing_ProcessTake("),
    extract_func(dssthing, "void sithDSSThing_CreateThing("),
    extract_func(dssthing, "int sithDSSThing_ProcessCreateThing("),
    extract_func(dssthing, "void sithDSSThing_DestroyThing("),
    extract_func(dssthing, "int sithDSSThing_ProcessDestroyThing("),
    extract_func(dssthing, "int sithDSSThing_ProcessMOTSNew1("),
    extract_func(item, "void sithItem_SetItemTaken("),
    extract_func(item, "void sithItem_DestroyItem("),
    extract_func(player, "int sithPlayer_ShowPlayer("),
    extract_func(thing, "SithThing* sithThing_GetGuidThing("),
    extract_func(thing, "void sithThing_DestroyThing("),
    extract_func(thing, "void sithThing_RemoveThing("),
    extract_func(thing, "void sithThing_SyncThing("),
    extract_func(thing, "void sithThing_SyncThings("),
    extract_func(collision, "flex_t sithCollision_MoveThing("),
]

has_tombstones = bool(extract_func(dssthing, "void sithDSSThing_ResetRemovedGuids(", optional=True))
header = "#define HAS_REMOVED_GUID_TOMBSTONES 1\n" if has_tombstones else ""
(out / "ghost-items-code.inc").write_text(header + "\n\n".join(p for p in parts if p) + "\n", encoding="utf-8")
PY

echo "== host (cc)"
cc -std=gnu11 -O2 -Wall -Werror -Wno-unused-variable -Wno-unused-function -Wno-unused-value \
   -Wno-parentheses -Wno-strict-aliasing -fno-strict-aliasing -DPLATFORM_WSRELAY -DQOL_IMPROVEMENTS \
   -DNO_JK_MMAP -DLINUX -DSTDSOUND_OPENAL -I"$top/src" -I"$out" \
   "$top/packaging/wasm/test/ghost-items-test.c" -lm -o "$out/ghost-items-test"
"$out/ghost-items-test"

echo "== host ASan+UBSan"
cc -std=gnu11 -O1 -g -fsanitize=address,undefined -fno-sanitize=alignment -fno-sanitize-recover=all \
   -fno-omit-frame-pointer -Wall -Werror -Wno-unused-variable -Wno-unused-function -Wno-unused-value \
   -Wno-parentheses -Wno-strict-aliasing -fno-strict-aliasing -DPLATFORM_WSRELAY -DQOL_IMPROVEMENTS \
   -DNO_JK_MMAP -DLINUX -DSTDSOUND_OPENAL -I"$top/src" -I"$out" \
   "$top/packaging/wasm/test/ghost-items-test.c" -lm -o "$out/ghost-items-test-asan"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 "$out/ghost-items-test-asan"

if command -v emcc >/dev/null 2>&1 && command -v node >/dev/null 2>&1; then
    echo "== wasm32 (emcc + node)"
    emcc -std=gnu11 -O2 -Wall -Werror -Wno-unused-variable -Wno-unused-function -Wno-unused-value \
        -Wno-parentheses -Wno-strict-aliasing -fno-strict-aliasing -DARCH_WASM -DLINUX -DLINUX_TMP \
        -DNO_JK_MMAP -DPLATFORM_POSIX -DPLATFORM_WSRELAY -DQOL_IMPROVEMENTS -DSTDSOUND_OPENAL \
        -fshort-wchar -fno-builtin-wcslen -I"$top/src" -I"$out" \
        "$top/packaging/wasm/test/ghost-items-test.c" -lm -o "$out/ghost-items-test-wasm.js"
    node "$out/ghost-items-test-wasm.js"
fi
