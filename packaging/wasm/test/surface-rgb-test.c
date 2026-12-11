// Tests which levels draw their walls from their stored red, green and blue
// light, with the tree's own sithRender_LevelStoresSurfaceRGB and
// sithRender_WorldDrawsStoredRGB (src/Engine/sithRender.c). Built and run by
// surface-rgb-test.sh, which cuts the functions out of the source.
//
// MotS levels store four light values per surface corner (white, red, green,
// blue) and are drawn from the color ones under render flag 0x80. A JK-mode
// level can store the same four-channel rows; sithSurface loads them and
// marks the surface SITH_SURFACE_1000000, but its walls were drawn grey and
// took their color only while a colored saber light was in view (colored
// saber glow). Checked here:
// - a JK-mode level with any four-channel surface is drawn from its stored
//   color when accelerated, wherever that surface comes in the list;
// - stock JK levels (one value per corner, every other surface flag) are
//   not, so they keep the colored saber glow path as before;
// - MotS mode is decided by render flag 0x80 alone, as before, and never by
//   the surface scan;
// - the software renderer is never switched;
// - no world, no surfaces and no surface list are handled.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define JKM_LIGHTING
#define LIKELY(x) (x)

// Only the fields the code reads.
typedef struct SithSurface { uint32_t index; uint32_t flags; } SithSurface;
typedef struct SithWorld { int32_t numSurfaces; SithSurface* surfaces; } SithWorld;

static int32_t Main_bMotsCompat = 0;
static int rdroid_curAcceleration = 0;
static int sithRender_renderflags = 0;
static int sithRender_bLevelSurfaceRGB = 0;

static int sithRender_bColoredWorld;
static int colorMode, seenModes[4];
static void rdSetVertexColorMode(int value) { colorMode = value; }

#include "surface-rgb-code.inc"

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

// The render flags each game sets (jkMain.c, through sithRender_SetRenderFlags):
// MotS draws its world from stored color, Jedi Knight does not.
#define FLAGS_JK   0x2a
#define FLAGS_MOTS 0xaa

static uint32_t rng = 12345;
static uint32_t next_rand(void)
{
    rng = rng * 1103515245u + 12345u;
    return rng >> 8;
}

// A world of n surfaces with assorted flags other than the four-channel one,
// as a stock JK level has; rgb_at >= 0 marks that surface four-channel.
static SithWorld make_world(int n, int rgb_at, SithSurface* storage)
{
    for (int i = 0; i < n; i++)
    {
        storage[i].index = (uint32_t)i;
        storage[i].flags = next_rand() & ~(uint32_t)SITH_SURFACE_1000000;
    }
    if (rgb_at >= 0)
        storage[rgb_at].flags |= SITH_SURFACE_1000000;
    SithWorld w = { n, storage };
    return w;
}

// What sithRender_Open leaves set for a world, then what sithRender_RenderSectors
// and sithRender_RenderAlphaAdjoins decide from it.
static int drawn_from_stored_color(const SithWorld* w, int bMots, int bAccel)
{
    Main_bMotsCompat = bMots;
    sithRender_renderflags = bMots ? FLAGS_MOTS : FLAGS_JK;
    rdroid_curAcceleration = bAccel;
    sithRender_bLevelSurfaceRGB = sithRender_LevelStoresSurfaceRGB(w);
    return sithRender_WorldDrawsStoredRGB();
}

int main(void)
{
    enum { N = 4096 };
    SithSurface* s = calloc(N, sizeof(*s));
    if (!s)
        return 2;

    CHECK(SITH_SURFACE_1000000 == 0x1000000, "SITH_SURFACE_1000000 is 0x%x", (unsigned)SITH_SURFACE_1000000);

    // A JK-mode level with four-channel surfaces, wherever they are.
    {
        int at[] = { 0, 1, N / 2, N - 2, N - 1 };
        for (size_t k = 0; k < sizeof(at) / sizeof(at[0]); k++)
        {
            SithWorld w = make_world(N, at[k], s);
            CHECK(drawn_from_stored_color(&w, 0, 1) == 1, "JK level, four-channel surface %d of %d: not drawn from stored color", at[k], N);
            CHECK(drawn_from_stored_color(&w, 0, 0) == 0, "JK level, four-channel surface %d: the software renderer was switched", at[k]);
        }
        printf("JK-mode level with a four-channel surface first, second, in the middle, second last or last of %d: drawn from stored color when accelerated, not in software\n", N);
    }

    // A one-surface level.
    {
        SithWorld w = make_world(1, 0, s);
        CHECK(drawn_from_stored_color(&w, 0, 1) == 1, "one four-channel surface: not drawn from stored color");
    }

    // Stock JK levels: every surface flag but the four-channel one, many times over.
    {
        int wrong = 0;
        for (int t = 0; t < 200; t++)
        {
            SithWorld w = make_world(1 + (int)(next_rand() % N), -1, s);
            if (drawn_from_stored_color(&w, 0, 1) != 0)
                wrong++;
        }
        CHECK(wrong == 0, "%d of 200 stock JK levels drawn from stored color", wrong);
        for (int i = 0; i < N; i++)
            s[i].flags = ~(uint32_t)SITH_SURFACE_1000000;
        SithWorld w = { N, s };
        CHECK(drawn_from_stored_color(&w, 0, 1) == 0, "a JK level with every other surface flag set: drawn from stored color");
        printf("200 stock JK levels, and one with every other surface flag set: not drawn from stored color\n");
    }

    // MotS mode: render flag 0x80 decides, the surface scan never does.
    {
        SithWorld rgb = make_world(N, N / 3, s);
        CHECK(drawn_from_stored_color(&rgb, 1, 1) == 1, "MotS level: not drawn from stored color");
        CHECK(sithRender_bLevelSurfaceRGB == 0, "MotS level: the JK surface scan was used");
        CHECK(drawn_from_stored_color(&rgb, 1, 0) == 0, "MotS level: the software renderer was switched");
        SithWorld mono = make_world(N, -1, s);
        CHECK(drawn_from_stored_color(&mono, 1, 1) == 1, "MotS level without four-channel surfaces: not drawn from stored color");
        printf("MotS mode: drawn from stored color through render flag 0x80 when accelerated, with or without four-channel surfaces, never through the scan\n");
    }

    // No world, no surface list, no surfaces.
    {
        CHECK(drawn_from_stored_color(NULL, 0, 1) == 0, "no world: drawn from stored color");
        SithWorld nolist = { N, NULL };
        CHECK(drawn_from_stored_color(&nolist, 0, 1) == 0, "no surface list: drawn from stored color");
        SithWorld empty = make_world(N, 0, s);
        empty.numSurfaces = 0;
        CHECK(drawn_from_stored_color(&empty, 0, 1) == 0, "no surfaces: drawn from stored color");
        printf("No world, no surface list and no surfaces: not drawn from stored color\n");
    }

    // The level after this one: a stock level after a four-channel one goes back.
    {
        SithWorld rgb = make_world(N, 7, s);
        CHECK(drawn_from_stored_color(&rgb, 0, 1) == 1, "first level: not drawn from stored color");
        SithWorld mono = make_world(N, -1, s);
        CHECK(drawn_from_stored_color(&mono, 0, 1) == 0, "the next, stock level kept the last level's stored color");
        printf("A stock JK level opened after a four-channel one is drawn as before\n");
    }

    // A colored JK wall must return ordinary models to their own draw mode.
    // Explicit flag 0x80 keeps the original whole-pass behavior.
    rdroid_curAcceleration = 1;
    for (int flag = 0; flag <= 1; ++flag) {
        for (int row = 0; row <= 1; ++row) {
            for (int saber = 0; saber <= 1; ++saber) {
                sithRender_renderflags = flag ? FLAGS_MOTS : FLAGS_JK;
                sithRender_bLevelSurfaceRGB = row;
                sithRender_bColoredWorld = saber;
                colorMode = 0;
                probe_surface_modes();
                int walls = flag || row || saber;
                CHECK(seenModes[0] == walls && seenModes[1] == flag
                      && seenModes[2] == walls && seenModes[3] == flag,
                      "wrong wall/model/next wall/final modes, flag=%d row=%d saber=%d",
                      flag, row, saber);
            }
        }
    }

    free(s);
    printf("%s: %d checks, %d failed\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
