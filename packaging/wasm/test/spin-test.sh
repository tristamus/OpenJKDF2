#!/bin/sh
# Builds and runs spin-test.c on this tree's own code for a spinning pickup:
# the turn each physics step gives it and the fix-up of its orient now and
# then (rdMatrix_*, stdMath_*, SITHPHYSICS_NORMALIZE_DUE in
# src/Engine/sithPhysics.h), and the angles a message sends for it
# (sithDSSThing_ExtractSentAngles in src/Dss/sithDSSThing.c). Those files
# can't be compiled on their own, so the functions are cut out of them first.
# From the top of the source tree:
#
#   sh packaging/wasm/test/spin-test.sh [other source tree]
#
# Another tree runs the same tests on that tree's code.
set -eu

top=$(cd "$(dirname "$0")/../../.." && pwd)
src=${1:-$top}/src
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

# Prints the lines of src/$1 from the first one that starts with $2 and is
# not a declaration (ending in ";") to the next one that starts with "}".
cut_out() {
    if ! awk -v a="$2" '
            !p && index($0, a) == 1 && !/;[ \t]*$/ { p = 1; print; next }
            p { print }
            p && index($0, "}") == 1 { done = 1; exit }
            END { exit !done }' "$src/$1"
    then
        echo "spin-test.sh: no \"$2\" in src/$1" >&2
        exit 1
    fi
}

{
    for f in 'flex_t stdMath_FlexPower(' 'flex_t stdMath_Floor(' 'flex_t stdMath_NormalizeAngle(' \
             'flex_t stdMath_Sqrt(' 'void stdMath_SinCos(' 'flex_t stdMath_ArcSin3('; do
        cut_out General/stdMath.c "$f"
    done
    for f in 'flex_t rdVector_Dot3(' 'flex_t rdVector_Len3(' 'flex_t rdVector_Normalize3Acc('; do
        cut_out Primitives/rdVector.c "$f"
    done
    for f in 'void rdMatrix_Build34(' 'void rdMatrix_BuildRotate34(' 'void rdMatrix_Copy34(' \
             'void rdMatrix_Multiply34(' 'void rdMatrix_PreMultiply34(' 'void rdMatrix_Normalize34(' \
             'void rdMatrix_ExtractAngles34('; do
        cut_out Primitives/rdMatrix.c "$f"
    done
    cut_out Dss/sithDSSThing.c 'static void sithDSSThing_ExtractSentAngles('
    if ! grep -E '^#define SITHPHYSICS_NORMALIZE_DUE\(' "$src/Engine/sithPhysics.h"; then
        echo "spin-test.sh: no SITHPHYSICS_NORMALIZE_DUE in src/Engine/sithPhysics.h" >&2
        exit 1
    fi
} > "$out/spin-code.inc"

cp "$src/General/stdMathTables.h" "$out/stdMathTables.h"
cc -std=c11 -O2 -Wall -Werror -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-parentheses -I"$out" -o "$out/spin-test" "$top/packaging/wasm/test/spin-test.c" -lm
"$out/spin-test"
