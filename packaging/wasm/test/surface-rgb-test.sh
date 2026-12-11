#!/bin/sh
# Builds and runs surface-rgb-test.c on this tree's own code for a JK level
# that stores red, green and blue light for its walls (MotS-style
# four-channel surface rows): sithRender_LevelStoresSurfaceRGB and
# sithRender_WorldDrawsStoredRGB in src/Engine/sithRender.c, with the
# SITH_SURFACE_1000000 value from src/World/sithSurface.h. sithRender.c
# can't be compiled on its own, so the functions are cut out of it first.
# From the top of the source tree:
#
#   sh packaging/wasm/test/surface-rgb-test.sh [other source tree]
#
# Another tree runs the same tests on that tree's code.
set -eu

top=$(cd "$(dirname "$0")/../../.." && pwd)
src=${1:-$top}/src
render=Engine/sithRender.c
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
        echo "surface-rgb-test.sh: no \"$2\" in src/$1" >&2
        exit 1
    fi
}

{
    flag=$(sed -n 's/^[ \t]*SITH_SURFACE_1000000[ \t]*=[ \t]*\(0x[0-9A-Fa-f]*\),.*$/\1/p' "$src/World/sithSurface.h")
    if [ -z "$flag" ]; then
        echo "surface-rgb-test.sh: no SITH_SURFACE_1000000 in src/World/sithSurface.h" >&2
        exit 1
    fi
    echo "#define SITH_SURFACE_1000000 $flag"
    cut_out "$render" 'static int sithRender_LevelStoresSurfaceRGB('
    cut_out "$render" 'static int sithRender_WorldDrawsStoredRGB('

    # Run the same draws as the opaque-sector pass, with just its mode changes.
    # Keep draw labels for walls, ordinary level models and the following sector.
    awk '
        /^void sithRender_RenderSectors\(\)/ { draw = 1 }
        draw && /int bJKSurfaceRGB = LIKELY/ { init = 1; print "static void probe_surface_modes(void) {" }
        init { print; if (/;/) init = 0; next }
        draw && /if \(sithRender_renderflags & 0x80\) \{/ { start = 1 }
        start { print; if (/rdSetVertexColorMode\(0\);/) { print "}"; start = 0 }; next }
        draw && /if \(bJKSurfaceRGB\)/ && !/else if/ {
            print "seenModes[" n++ "] = colorMode;"; print; getline; print
        }
        n == 3 { print "seenModes[3] = colorMode; }"; ok = 1; exit }
        END { exit !ok }' "$src/$render"
} > "$out/surface-rgb-code.inc"

cc -std=c11 -O2 -Wall -Werror -Wno-unused-function -I"$out" -o "$out/surface-rgb-test" "$top/packaging/wasm/test/surface-rgb-test.c"
"$out/surface-rgb-test"
