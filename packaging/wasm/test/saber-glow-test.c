#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define __strcmpi _stricmp
#else
#include <strings.h>
#define __strcmpi strcasecmp
#endif

/* Only model/material fields read by the resolver are needed. */
typedef float flex_t, flex32_t;
typedef struct { flex_t x, y, z; } rdVector3;
typedef struct { uint8_t r, g, b; } rdColor24;
typedef struct {
    struct { struct { int is16bit; } format; int width, height, rowSize; } format;
    void* surface_lock_alloc;
} tVBuffer;
typedef struct { int num_mipmaps, alpha_en, color_transparent; tVBuffer* texture_struct[1]; } rdTexture;
typedef struct { int num_textures, bDataLoaded; char mat_fpath[48]; rdTexture* textures; rdColor24* palette_alloc; } rdMaterial;
typedef struct { int sizeMaterials; rdMaterial** aMaterials; } rdModel3;
typedef struct { int id; } SithThing;
typedef struct {
    int type;
    rdModel3* model3;
    int* paJointMatrices;
    int* hierarchyNodes2;
    int* paJointAmputationFlags;
    SithThing* pThing;
} rdThing;
typedef struct { rdMaterial* material; } rdFace;
typedef struct { struct { rdFace face, tipFace; } polyline; rdThing rd_thing; rdVector3 saberGlowColor; int saberGlowFromWeapon; } jkPlayerInfo;
enum { RD_THING_MODEL3 = 1 };
static struct { struct { rdColor24 colors[256]; }* colormaps; }* sithWorld_g_pCurrentWorld;
static int locks, totalLocks;

static int stdDisplay_VBufferLock(tVBuffer* buf) { assert(buf); ++totalLocks; ++locks; return 1; }
static void stdDisplay_VBufferUnlock(tVBuffer* buf) { assert(buf && locks > 0); --locks; }
static void rdVector_Set3(rdVector3* o, flex_t x, flex_t y, flex_t z) { o->x = x; o->y = y; o->z = z; }
static void rdVector_Copy3(rdVector3* o, const rdVector3* src) { *o = *src; }
static void stdString_SafeStrCopy(char* dst, const char* src, size_t n) { snprintf(dst, n, "%s", src); }

/* Simulate the engine's three independent joint allocations and failure points. */
static int allocation, failure, outstanding;
static int* jointBuffer(void) {
    if (++allocation == failure)
        return NULL;
    ++outstanding;
    return malloc(sizeof(int));
}
static void rdThing_NewEntry(rdThing* t, SithThing* owner) { t->pThing = owner; }
static int rdThing_SetModel3(rdThing* t, rdModel3* model) {
    t->type = RD_THING_MODEL3;
    t->model3 = model;
    allocation = 0;
    return (t->paJointMatrices = jointBuffer()) &&
           (t->hierarchyNodes2 = jointBuffer()) &&
           (t->paJointAmputationFlags = jointBuffer());
}
static void releaseJoint(int* p) { if (p) { free(p); --outstanding; } }
static void rdThing_FreeEntry(rdThing* t) {
    releaseJoint(t->paJointMatrices);
    releaseJoint(t->hierarchyNodes2);
    releaseJoint(t->paJointAmputationFlags);
}

#include "saber-glow.inc"

static void expect(rdVector3 got, float r, float g, float b)
{
    assert(fabs(got.x - r) < 0.0001 && fabs(got.y - g) < 0.0001 && fabs(got.z - b) < 0.0001);
    assert(locks == 0);
}

static void testRetailIdentity(void)
{
    /* Padded opaque fixture in a retail layout. A signature match selects
       authored emission. Both a changed texel and a palette override invalidate it. */
    uint8_t pixels[256][35];
    memset(pixels, 1, sizeof(pixels));
    rdColor24 palette[256] = {{0}, {0, 255, 0}, {0, 255, 0}};
    tVBuffer buf = {{{0}, 32, 256, 35}, pixels};
    rdTexture tex = {1, 0, 0, {&buf}};
    rdMaterial mat = {1, 1, "SABERRED1.MAT", &tex, palette};
    jkSaberBladeColor blade = *jkSaber_FindBladeColor(&mat);
    blade.textureHash = UINT64_C(0xcfda2ac37bc82325);
    rdVector3 result;
    assert(jkSaber_GlowColorFromTexture(&mat, 0, &blade, NULL, &result));
    expect(result, 1, 0, 0);
    pixels[0][34] = 27; /* inactive padding */
    assert(jkSaber_GlowColorFromTexture(&mat, 0, &blade, NULL, &result));
    expect(result, 1, 0, 0);
    pixels[255][31] = 2;
    assert(jkSaber_GlowColorFromTexture(&mat, 0, &blade, NULL, &result));
    expect(result, 0, 1, 0);
    pixels[255][31] = 1;
    palette[1] = (rdColor24){100, 100, 100};
    assert(jkSaber_GlowColorFromTexture(&mat, 0, &blade, NULL, &result));
    expect(result, 1, 1, 1);
    snprintf(mat.mat_fpath, sizeof(mat.mat_fpath), "customred.mat");
    assert(!jkSaber_FindBladeColor(&mat));
}

static void testMaterialPrecedence(void)
{
    uint8_t blank[32][34] = {{0}}, green = 1, gray = 2;
    uint16_t red565 = 0xf800, blue565 = 0x001f;
    rdColor24 palette[256] = {{0}, {0, 255, 0}, {90, 90, 90}};
    tVBuffer sideBuf = {{{0}, 32, 32, 34}, blank};
    tVBuffer greenBuf = {{{0}, 1, 1, 1}, &green};
    tVBuffer grayBuf = {{{0}, 1, 1, 1}, &gray};
    tVBuffer redBuf = {{{1}, 1, 1, 2}, &red565};
    tVBuffer blueBuf = {{{1}, 1, 1, 2}, &blue565};
    rdTexture sideTex = {1, 1, 0, {&sideBuf}}, tipTex = {1, 0, 0, {&greenBuf}};
    rdTexture meshTex[] = {{1, 0, 0, {&redBuf}}, {1, 0, 0, {&blueBuf}}};
    rdMaterial side = {1, 1, "saberdpurple1.mat", &sideTex, palette};
    rdMaterial tip = {1, 1, "tip.mat", &tipTex, palette};
    rdMaterial mesh = {2, 1, "DPURPLEANIM.MAT", meshTex, NULL};
    rdMaterial hilt = {1, 1, "hilt.mat", &tipTex, palette};
    rdMaterial* materials[] = {&hilt, &mesh};
    rdModel3 model = {2, materials};
    jkPlayerInfo saber = {{{&side}, {NULL}}, {.type = RD_THING_MODEL3, .model3 = &model}, {0, 0, 0}, 0};
    jkSaber_CalcGlowColor(&saber, side.mat_fpath, NULL);
    expect(saber.saberGlowColor, 0.5f, 0, 0.5f);
    /* A later model-only switch presents green while the picker still says
       dark purple. A return to a plain hilt restores the fallback color. */
    rdMaterial greenMesh = {1, 1, "greenanim.mat", &tipTex, palette};
    materials[1] = &greenMesh;
    jkSaber_RefreshGlowForWeapon(&saber);
    expect(saber.saberGlowColor, 0, 1, 0);
    jkSaber_CalcGlowColor(&saber, side.mat_fpath, NULL);
    expect(saber.saberGlowColor, 0, 1, 0);
    materials[1] = &hilt;
    jkSaber_RefreshGlowForWeapon(&saber);
    expect(saber.saberGlowColor, 0.45f, 0.08f, 0.65f);
    rdMaterial blueMesh = {1, 1, "blueanim.mat", meshTex + 1, NULL};
    materials[0] = &blueMesh;
    materials[1] = &greenMesh;
    jkSaber_RefreshGlowForWeapon(&saber); /* ambiguous multi-blade model */
    expect(saber.saberGlowColor, 0.45f, 0.08f, 0.65f);
    materials[1] = &mesh; /* exact selected material wins within the model */
    jkSaber_RefreshGlowForWeapon(&saber);
    expect(saber.saberGlowColor, 0.5f, 0, 0.5f);
    saber.polyline.tipFace.material = &tip;
    jkSaber_CalcGlowColor(&saber, side.mat_fpath, NULL);
    expect(saber.saberGlowColor, 0, 1, 0);
    int before = totalLocks;
    jkSaber_RefreshGlowForWeapon(&saber);
    expect(saber.saberGlowColor, 0, 1, 0);
    assert(totalLocks == before); /* visible tip takes precedence without any new sampling */
    sideTex.texture_struct[0] = &grayBuf;
    jkSaber_CalcGlowColor(&saber, side.mat_fpath, NULL);
    expect(saber.saberGlowColor, 1, 1, 1);
    saber.polyline.tipFace.material = NULL;
    sideTex.texture_struct[0] = &sideBuf;
    saber.rd_thing.type = 0;
    jkSaber_CalcGlowColor(&saber, side.mat_fpath, NULL);
    expect(saber.saberGlowColor, 0.45f, 0.08f, 0.65f);
    /* Different transparent replacement: keep the prior filename fallback. */
    sideBuf.format.height = 8;
    saber.rd_thing.type = RD_THING_MODEL3;
    jkSaber_CalcGlowColor(&saber, side.mat_fpath, NULL);
    expect(saber.saberGlowColor, 0.70f, 0.25f, 1);
    snprintf(side.mat_fpath, sizeof(side.mat_fpath), "modded.mat");
    jkSaber_CalcGlowColor(&saber, side.mat_fpath, NULL);
    expect(saber.saberGlowColor, 1, 1, 1);
}

static void testWeaponReplacement(void)
{
    jkPlayerInfo actor = {0};
    rdModel3 first = {0}, second = {0};
    SithThing owner = {0};
    assert(jkSaber_SetWeaponModel(&actor, &first, &owner));
    rdThing initial = actor.rd_thing;
    assert(initial.model3 == &first && initial.pThing == &owner && outstanding == 3);
    for (int failAt = 1; failAt <= 3; ++failAt) {
        failure = failAt;
        assert(!jkSaber_SetWeaponModel(&actor, &second, NULL));
        assert(actor.rd_thing.model3 == &first && actor.rd_thing.pThing == &owner);
        assert(actor.rd_thing.paJointMatrices == initial.paJointMatrices && outstanding == 3);
    }
    allocation = 0;
    assert(!jkSaber_SetWeaponModel(&actor, &first, NULL));
    assert(actor.rd_thing.pThing == NULL && allocation == 0);
    assert(!jkSaber_SetWeaponModel(&actor, NULL, &owner));
    assert(actor.rd_thing.model3 == &first && outstanding == 3);
    failure = 0;
    assert(jkSaber_SetWeaponModel(&actor, &second, &owner));
    assert(actor.rd_thing.model3 == &second && actor.rd_thing.pThing == &owner && outstanding == 3);
    releaseJoint(actor.rd_thing.hierarchyNodes2);
    actor.rd_thing.hierarchyNodes2 = NULL;
    assert(jkSaber_SetWeaponModel(&actor, &second, NULL)); /* repair an incomplete old bind */
    assert(outstanding == 3 && actor.rd_thing.hierarchyNodes2);
    rdThing_FreeEntry(&actor.rd_thing);
    assert(outstanding == 0);
}

int main(void)
{
    testWeaponReplacement();
    testRetailIdentity();
    testMaterialPrecedence();
    puts("saber glow tests passed");
    return 0;
}
