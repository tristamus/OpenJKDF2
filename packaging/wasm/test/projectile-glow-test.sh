#!/bin/sh
set -eu
top=$(cd "$(dirname "$0")/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
sed -n '/^#define SITHRENDER_EMISSION_TINT/,/^\/\/ Added: colored saber glow. Room for/{
    /^\/\/ Added: colored saber glow. Room for/!p
}' "$top/src/Engine/sithRender.c" > "$out/projectile-glow.inc"
# sithRender.c includes sithRenderTdir.inc there.
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -I"$out" -I"$top/src/Engine" "$top/packaging/wasm/test/projectile-glow-test.c" -o "$out/test"
"$out/test"
# The same light gather runs on retro targets, which keep the original scalar.
sed '/^static void testSolidBolts(/,$d' "$top/packaging/wasm/test/projectile-glow-test.c" > "$out/retro.c"
cat >> "$out/retro.c" <<'EOF'
int main(void) {
    SithThing shot = {.type=SITH_THING_WEAPON};
    rdLight l = {{1,1,1},0};
    assert(!sithRender_PrepareThingLight(&l,&shot));
    shot.light=.5f;
    assert(sithRender_PrepareThingLight(&l,&shot) && l.intensity==.5f && l.rgb.y==1);
    return 0;
}
EOF
"${CC:-cc}" -std=c11 -DTARGET_RETRO_HOMEBREW -I"$out" -I"$top/src/Engine" "$out/retro.c" -o "$out/retro"
"$out/retro"
