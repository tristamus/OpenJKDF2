#!/bin/sh
# Builds and runs mots-engine-ports-test.c directly against production engine,
# COG, 3DO/MAT/cache, inventory, DSS, renderer, timing, audio, physics, and
# puppet functions extracted from src/.
#
#   sh packaging/wasm/test/mots-engine-ports-test.sh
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


def extract_func(text, header_prefix):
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
        raise RuntimeError(f"Function not found: {header_prefix}")

    indent = text[idx:cand]
    end_pat = re.compile(r"^" + re.escape(indent) + r"\}", re.MULTILINE)
    m = end_pat.search(text, idx)
    if not m:
        raise RuntimeError(f"Closing brace not found for: {header_prefix}")
    return text[idx : m.end()]


def extract_between(text, start_marker, end_marker, include_end=True):
    s = text.find(start_marker)
    if s < 0:
        raise RuntimeError(f"Start marker not found: {start_marker}")
    e = text.find(end_marker, s)
    if e < 0:
        raise RuntimeError(f"End marker not found: {end_marker}")
    return text[s : (e + len(end_marker) if include_end else e)]


cog_exec = read_src("Cog/sithCogExec.c")
cog_func = read_src("Cog/sithCogFunction.c")
cog_parse = read_src("Cog/sithCogParse.c")
rd_vec = read_src("Primitives/rdVector.c")
rd_model3 = read_src("Primitives/rdModel3.c")
rd_mat = read_src("Engine/rdMaterial.c")
sith_model = read_src("World/sithModel.c")
sith_sound = read_src("Devices/sithSound.c")
sith_world = read_src("World/sithWorld.c")
sith_inv = read_src("Gameplay/sithInventory.c")
sith_tpl = read_src("World/sithTemplate.c")
sith_dssthing = read_src("Dss/sithDSSThing.c")
jk_dss = read_src("Dss/jkDSS.c")
sith_comm = read_src("Devices/sithComm.c")
sith_dss = read_src("Dss/sithDSS.c")
sith_mixer = read_src("Devices/sithSoundMixer.c")
sith_main = read_src("Main/sithMain.c")
sith_phys = read_src("Engine/sithPhysics.c")
rd_light = read_src("Engine/rdLight.c")
rd_primit3 = read_src("Primitives/rdPrimit3.c")
rd_puppet = read_src("Engine/rdPuppet.c")

# 1. COG VM, VectorCross, Parser, and PopModel3/PopSound
(out / "cog.inc").write_text(
    "\n\n".join([
        extract_func(cog_exec, "sithSound* sithCogExec_PopSound("),
        extract_func(cog_exec, "rdModel3* sithCogExec_PopModel3("),
        extract_func(cog_exec, "void sithCogExec_PushStack("),
        extract_func(rd_vec, "void rdVector_Cross3("),
        extract_func(cog_func, "void sithCogFunction_VectorCross("),
        extract_func(cog_parse, "void sithCogParse_FreeParseTree("),
    ]) + "\n",
    encoding="utf-8",
)

# 2. rdModel3 face material index clamping
face_slice = extract_between(
    rd_model3,
    "                v36 = _atoi(tmpTxt);",
    "                rdMaterial_EnsureMetadata(face->material);",
    include_end=False,
)
(out / "rdmodel3_face.inc").write_text(
    "static void extracted_rdModel3_AssignFaceMaterial(rdModel3 *pModel3, rdFace *face, int j, const char *tmpTxt)\n{\n"
    "    int v36;\n"
    + face_slice
    + "}\n",
    encoding="utf-8",
)

# 3. rdMaterial mip chains + partial-EOF recovery
mat_helpers = extract_between(
    rd_mat,
    "static void rdMaterial_WordSafeStrCopy(",
    "#if defined(RDMATERIAL_LRU_LOAD_UNLOAD)",
    include_end=False,
)
(out / "rdmaterial.inc").write_text(
    mat_helpers + "\n" + extract_func(rd_mat, "int rdMaterial_LoadEntry_Common(") + "\n",
    encoding="utf-8",
)

# 4. sithModel & sithSound overflow pages + sithWorld_Shutdown
model_body = sith_model[sith_model.index("static tHashTable* sithModel_hashtable;") :]
sound_helpers = extract_between(
    sith_sound,
    "#ifdef NO_JK_MMAP\n// Published sound pointers",
    "// Un-inlined: searches semicolon-delimited",
    include_end=False,
)
(out / "world_caches.inc").write_text(
    "\n\n".join([
        model_body,
        sound_helpers,
        extract_func(sith_sound, "void sithSound_FreeWorldSounds("),
        extract_func(sith_sound, "int sithSound_New("),
        extract_func(sith_sound, "sithSound* sithSound_Load("),
        extract_func(sith_sound, "sithSound* sithSound_GetFromIdx("),
        extract_func(sith_world, "void sithWorld_Shutdown("),
    ]) + "\n",
    encoding="utf-8",
)

# 5. Inventory, Backpack, DSSThing, Team Skins, sithComm, sithDSS
jk_team_tables = extract_between(
    jk_dss,
    "const char* jkDSS_aKyTeamModels[5] =",
    "// MOTS added\nint jkDSS_005aec8c",
    include_end=False,
)
(out / "gameplay_dss.inc").write_text(
    "\n\n".join([
        "#define SITHINVENTORY_NUM_HOTKEYS (SITHINVENTORY_NUM_POWERKEYBINDS - 1)",
        extract_func(sith_inv, "int sithInventory_GetNumBackpackItems("),
        extract_func(sith_inv, "void sithInventory_PickupBackpack("),
        extract_func(sith_inv, "int sithInventory_GetBackpackItemID("),
        extract_func(sith_inv, "flex_t sithInventory_GetBackpackItemValue("),
        extract_func(sith_inv, "int sithInventory_HandleInvSkillKeys("),
        extract_func(sith_inv, "int sithInventory_KeybindInit("),
        extract_func(sith_tpl, "SithThing* sithTemplate_GetTemplateByIndex("),
        "#ifdef PLATFORM_WSRELAY\n" + extract_func(sith_dssthing, "static int sithDSSThing_DuelOwner(") + "\n#endif",
        extract_func(sith_dssthing, "static int sithDSSThing_RemovedGuidOp("),
        extract_func(sith_dssthing, "void sithDSSThing_UpdateState("),
        extract_func(sith_dssthing, "int sithDSSThing_ProcessStateUpdate("),
        extract_func(sith_dssthing, "int sithDSSThing_ProcessFullDescription("),
        extract_func(sith_dssthing, "void sithDSSThing_Take("),
        jk_team_tables,
        extract_func(jk_dss, "int jkDSS_ProcessSetTeam("),
        extract_func(sith_comm, "void sithMessage_RegisterFunction("),
        extract_func(sith_comm, "int sithMessage_ProcessMessages("),
        extract_func(sith_comm, "int sithMessage_Process("),
        extract_func(sith_dss, "const char* sithDSS_IdToStr("),
    ]) + "\n",
    encoding="utf-8",
)

# 6. Voice gate, stepped clocks, fixed-step accel, rdLight NULL base, rdPrimit3 RGB, rdPuppet handles
sith_main_active = sith_main[sith_main.index("sithSoundMixer_ResumeMusic(0);") :]
stepped_block = extract_between(
    sith_main_active,
    "        if (NEEDS_STEPPED_PHYS) {\n            // Run all physics at a fixed timestep",
    "\n        else\n#endif\n        {\n            sithInterp_FrameNotStepped",
    include_end=False,
)
primit_rgb = extract_between(
    rd_primit3,
    "        case 3:\n            if (idxInfo->numVertices != 0x0) {",
    "            return;",
    include_end=True,
)
puppet_handles = extract_between(
    rd_puppet,
    "typedef struct ProtectedTrackHandle",
    "// Added: the time a track plays a node at",
    include_end=False,
)
(out / "engine_misc.inc").write_text(
    "\n\n".join([
        extract_func(sith_mixer, "sithPlayingSound* sithSoundMixer_PlaySoundThing("),
        "static void extracted_sithMain_SteppedUpdate(void)\n{\n" + stepped_block + "\n}",
        extract_func(sith_phys, "void sithPhysics_UpdateThing("),
        extract_func(rd_light, "flex_t rdLight_CalcVertexIntensities("),
        extract_func(rd_light, "void rdLight_CalcVertexIntensitiesRGBFromBase("),
        "static void extracted_rdPrimit3_ClipFaceRGB(rdClipFrustum *pClipFrustum, rdMeshinfo *idxInfo, rdMeshinfo *mesh_out)\n{\n"
        "    rdVector3 *prVar1, *prVar3, *prVar19;\n"
        "    flex_t *pfVar5, *pfVar6, *pfVar7, *pfVar8;\n"
        "    int *piVar17;\n"
        "    int iVar12;\n"
        "    flex_t fVar14;\n"
        "    unsigned int uVar15;\n"
        "    switch (3) {\n" + primit_rgb + "\n    }\n}",
        puppet_handles,
        extract_func(rd_puppet, "int rdPuppet_RemoveTrack("),
        extract_func(rd_puppet, "void rdPuppet_ResetTrack("),
        extract_func(rd_puppet, "int rdPuppet_AddTrack("),
        extract_func(rd_puppet, "int rdPuppet_NewEntry("),
        extract_func(rd_puppet, "void rdPuppet_Free("),
    ]) + "\n",
    encoding="utf-8",
)
PY

COMMON_FLAGS="-std=gnu11 -O2 -Wall -Werror -Wno-parentheses -Wno-unused-label -Wno-unused-variable -Wno-unused-value -Wno-unused-function -Wno-strict-aliasing -Wno-format-overflow -fno-strict-aliasing -DPLATFORM_POSIX -DPLATFORM_WSRELAY -DQOL_IMPROVEMENTS -DSDL2_RENDER -DNO_JK_MMAP -DLINUX -DSTDSOUND_OPENAL -I$out -I$top/src"

echo "== host (${CC:-cc})"
"${CC:-cc}" $COMMON_FLAGS "$top/packaging/wasm/test/mots-engine-ports-test.c" -o "$out/mots-engine-ports-test" -lm
"$out/mots-engine-ports-test"

echo "== host COG_DYNAMIC_STACKS (${CC:-cc})"
"${CC:-cc}" $COMMON_FLAGS -DCOG_DYNAMIC_STACKS -DCOG_DYNAMIC_STACKS_INCREMENT=32 \
    "$top/packaging/wasm/test/mots-engine-ports-test.c" -o "$out/mots-engine-ports-dynstack" -lm
"$out/mots-engine-ports-dynstack"

# Run an ASan+UBSan pass when the host compiler runtime supports it.
# (-fno-sanitize=alignment allows sithMulti.h's byte-packed NETMSG_PUSH*/POP* macros.)
if "${CC:-cc}" $COMMON_FLAGS -fsanitize=address,undefined -fno-sanitize=alignment -fno-sanitize-recover=all \
   "$top/packaging/wasm/test/mots-engine-ports-test.c" -o "$out/mots-engine-ports-asan" -lm 2>/dev/null; then
    echo "== host ASan+UBSan"
    ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 "$out/mots-engine-ports-asan"
fi

# When Emscripten is active in PATH, also verify 32-bit wasm32 layout & behavior.
if command -v emcc >/dev/null 2>&1 && command -v node >/dev/null 2>&1; then
    echo "== wasm32 (emcc + node)"
    emcc -std=gnu11 -O2 --profiling-funcs -Wall -Werror -Wno-parentheses -Wno-unused-label -Wno-unused-variable -Wno-unused-value -Wno-unused-function \
        -DARCH_WASM -DLINUX -DLINUX_TMP -DNO_JK_MMAP -DPLATFORM_POSIX -DPLATFORM_WSRELAY \
        -DQOL_IMPROVEMENTS -DSDL2_RENDER -DSTDSOUND_OPENAL -DTARGET_CAN_JKGM \
        -fshort-wchar -fno-builtin-wcslen -sSTACK_SIZE=4194304 -I"$out" -I"$top/src" \
        "$top/packaging/wasm/test/mots-engine-ports-test.c" -o "$out/mots-engine-ports-wasm.js" -lm
    node "$out/mots-engine-ports-wasm.js"
fi
