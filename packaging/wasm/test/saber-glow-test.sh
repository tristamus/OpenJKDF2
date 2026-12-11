#!/bin/sh
# Exercise the production glow resolver with generated textures and model materials.
set -eu
top=$(cd "$(dirname "$0")/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
sed -n '/^typedef struct jkSaberBladeColor$/,/^void jkSaber_InitializeSaberInfo(/{
    /^void jkSaber_InitializeSaberInfo(/!p
}' "$top/src/Gameplay/jkSaber.c" > "$out/saber-glow.inc"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -I"$out" "$top/packaging/wasm/test/saber-glow-test.c" -o "$out/test"
"$out/test"
