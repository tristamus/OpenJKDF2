#!/bin/sh
# Builds and runs static-index-test.c directly against the tree's production
# template, COG and DSS thing functions cut out of src/.
#
#   sh packaging/wasm/test/static-index-test.sh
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
thing = read_src("World/sithThing.c")
tpl = read_src("World/sithTemplate.c")
cog = read_src("Cog/sithCog.c")

parts = [
    extract_func(tpl, "SithThing* sithTemplate_GetTemplateByIndex("),
    extract_func(cog, "sithCog* sithCog_GetCogByIndex("),
    "#ifdef PLATFORM_WSRELAY\n" + extract_func(dssthing, "static int sithDSSThing_DuelOwner(") + "\n#endif",
    # Present once the ghost-item fix is merged; the create handlers then call it.
    extract_func(dssthing, "static int sithDSSThing_RemovedGuidOp(", optional=True),
    # The ghost-item fix also hands a create to its deferred pickup requests.
    # Those take paths are covered by ghost-items-test; these index tests
    # never queue one, so a no-op stands in for it here.
    "static void sithDSSThing_ApplyPendingTake(SithThing *item) { (void)item; }"
    if "sithDSSThing_ApplyPendingTake(" in dssthing else "",
    extract_func(dssthing, "int sithDSSThing_ProcessFullDescription("),
    extract_func(dssthing, "void sithDSSThing_CreateThing("),
    extract_func(dssthing, "int sithDSSThing_ProcessCreateThing("),
    extract_func(dssthing, "int sithDSSThing_ProcessMOTSNew1("),
    extract_func(thing, "SithThing* sithThing_GetGuidThing("),
]

(out / "static-index-code.inc").write_text("\n\n".join(p for p in parts if p) + "\n", encoding="utf-8")
PY

echo "== host (cc)"
cc -std=gnu11 -O2 -Wall -Werror -Wno-unused-variable -Wno-unused-function -Wno-unused-value \
   -Wno-parentheses -Wno-strict-aliasing -fno-strict-aliasing -DPLATFORM_WSRELAY -DQOL_IMPROVEMENTS \
   -DNO_JK_MMAP -DLINUX -DSTDSOUND_OPENAL -I"$top/src" -I"$out" \
   "$top/packaging/wasm/test/static-index-test.c" -lm -o "$out/static-index-test"
"$out/static-index-test"

echo "== host ASan+UBSan"
cc -std=gnu11 -O1 -g -fsanitize=address,undefined -fno-sanitize=alignment -fno-sanitize-recover=all \
   -fno-omit-frame-pointer -Wall -Werror -Wno-unused-variable -Wno-unused-function -Wno-unused-value \
   -Wno-parentheses -Wno-strict-aliasing -fno-strict-aliasing -DPLATFORM_WSRELAY -DQOL_IMPROVEMENTS \
   -DNO_JK_MMAP -DLINUX -DSTDSOUND_OPENAL -I"$top/src" -I"$out" \
   "$top/packaging/wasm/test/static-index-test.c" -lm -o "$out/static-index-test-asan"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 "$out/static-index-test-asan"

if command -v emcc >/dev/null 2>&1 && command -v node >/dev/null 2>&1; then
    echo "== wasm32 (emcc + node)"
    emcc -std=gnu11 -O2 -Wall -Werror -Wno-unused-variable -Wno-unused-function -Wno-unused-value \
        -Wno-parentheses -Wno-strict-aliasing -fno-strict-aliasing -DARCH_WASM -DLINUX -DLINUX_TMP \
        -DNO_JK_MMAP -DPLATFORM_POSIX -DPLATFORM_WSRELAY -DQOL_IMPROVEMENTS -DSTDSOUND_OPENAL \
        -fshort-wchar -fno-builtin-wcslen -I"$top/src" -I"$out" \
        "$top/packaging/wasm/test/static-index-test.c" -lm -o "$out/static-index-test-wasm.js"
    node "$out/static-index-test-wasm.js"
fi
