#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define __strcmpi _stricmp
#else
#include <strings.h>
#define __strcmpi strcasecmp
#endif

typedef float flex_t;
typedef struct { flex_t x,y,z; } rdVector3;
typedef struct { rdVector3 rgb; flex_t intensity; } rdLight;
typedef struct { uint8_t r,g,b; } rdColor24;
typedef struct { rdColor24 colors[256]; } rdColormap;
typedef struct { rdColormap* colormap; } SithSector;
typedef struct { rdColormap* colormaps; } SithWorld;
typedef struct {
    struct { struct { int is16bit; } format; int width,height,rowSize; } format;
    uint8_t* surface_lock_alloc;
} tVBuffer;
typedef struct { int num_mipmaps; tVBuffer* texture_struct[1]; int alpha_en,color_transparent,has_jkgm_override; } rdTexture;
typedef struct { unsigned texture_type,solidColor; } rdTexinfoHeader;
typedef struct { rdTexinfoHeader header; rdTexture* texture_ptr; } rdTexinfo;
typedef struct { char mat_fpath[32]; unsigned num_texinfo,num_textures; rdTexinfo* texinfos[1]; rdTexture* textures; } rdMaterial;
typedef struct { rdMaterial* material; unsigned numVertices; int* vertexPosIdx; } rdFace;
typedef struct { int numVertices,numFaces; rdVector3* aVertices; rdFace* faces; } rdMesh;
typedef struct { int numMeshes; rdMesh* aMeshes; } rdGeoset;
typedef struct { char filename[32]; unsigned sizeMaterials,numGeos; rdGeoset aGeos[1]; rdMaterial** aMaterials; } rdModel3;
typedef struct { char path[32]; rdFace face; } rdSprite;
typedef struct { int type; rdModel3* model3; rdSprite* sprite3; } rdThing;
typedef struct { rdVector3 saberGlowColor; } jkPlayerInfo;
typedef struct SithThing { int type; flex_t light; int bExplicitThingLight; struct SithThing* pTemplate; rdThing renderData; SithSector* sector; jkPlayerInfo* playerInfo; } SithThing;
enum {RD_THING_MODEL3=1, RD_THING_SPRITE3=2, SITH_THING_WEAPON=3, SITH_THING_COG=4};
static int jkTdir_active; /* the TDiR SE mod's fighters are on (jkTdir.h) */
static int rdroid_curAcceleration=1;
static int jkPlayer_enableProjectileGlow=1, jkPlayer_enableSaberGlow=1, sithRender_bColoredLights;
static int locks, lockCount;
static SithWorld* sithWorld_g_pCurrentWorld;
static SithThing original;
static SithThing* sithTemplate_GetTemplate(const char* n) { return !strcmp(n,"+concbullet") ? &original : NULL; }
static void rdVector_Set3(rdVector3* v, flex_t x, flex_t y, flex_t z) { v->x=x; v->y=y; v->z=z; }
static void rdVector_Scale3(rdVector3* v, const rdVector3* w, flex_t a) { rdVector_Set3(v,w->x*a,w->y*a,w->z*a); }
static int stdDisplay_VBufferLock(tVBuffer* v) { assert(v); ++locks; ++lockCount; return 1; }
static void stdDisplay_VBufferUnlock(tVBuffer* v) { assert(v && locks>0); --locks; }
#include "projectile-glow.inc"

static void testSolidBolts(void)
{
    const char* const parts[][3] = {
        {"bow0.3do","bow0top.mat","bow0side.mat"}, {"bow1.3do","bry1top.mat","bow1side.mat"},
        {"bry0.3do","bry0top.mat","bry0side.mat"}, {"bry1.3do","bry1top.mat","bry1side.mat"},
        {"str0.3do","str0top.mat","str0side.mat"}, {"rpt0.3do","rpt0top.mat","con0side.mat"},
        {"eweb0.3do","eweb0top.mat","eweb0sid.mat"}, {"con0.3do","con0top.mat","con0side.mat"}
    };
    rdColormap cmp = {0};
    cmp.colors[20] = (rdColor24){20,170,40};
    rdTexinfo topCel = {{0,20},NULL}, coreCel = {{0,16},NULL};
    rdMaterial top = {.num_texinfo=1,.texinfos={&topCel}}, core = {.num_texinfo=1,.texinfos={&coreCel}};
    rdMaterial* mats[] = {&core,&top};
    rdModel3 model = {.sizeMaterials=2,.aMaterials=mats};
    SithSector sector = {&cmp};
    SithThing shot = {.type=SITH_THING_WEAPON,.light=.5f,.renderData={RD_THING_MODEL3,&model,NULL},.sector=&sector,.pTemplate=&original};
    for (size_t i=0;i<sizeof(parts)/sizeof(parts[0]);++i) {
        snprintf(model.filename,sizeof(model.filename),"%s",parts[i][0]); snprintf(top.mat_fpath,sizeof(top.mat_fpath),"%s",parts[i][1]); snprintf(core.mat_fpath,sizeof(core.mat_fpath),"%s",parts[i][2]);
        rdLight l={{1,1,1},0};
        assert(sithRender_PrepareThingLight(&l,&shot) && l.intensity==.5f && l.rgb.y>l.rgb.x && l.rgb.y>l.rgb.z);
    }
    rdLight white={{1,1,1},0}; shot.light=0;
    assert(!sithRender_PrepareThingLight(&white,&shot)); /* geometry replacement with the same names */
    shot.light=.25f; shot.type=0;
    assert(sithRender_PrepareThingLight(&white,&shot) && white.rgb.y==1 && white.intensity==.25f);
    shot.type=SITH_THING_WEAPON; topCel.header.solidColor=255;
    cmp.colors[255]=(rdColor24){170,10,140};
    rdLight changed={{1,1,1},0};
    assert(sithRender_PrepareThingLight(&changed,&shot) && changed.rgb.x>changed.rgb.y && changed.rgb.z>changed.rgb.y);
    snprintf(model.filename,sizeof(model.filename),"%s","modified.3do");
    assert(sithRender_PrepareThingLight(&white,&shot) && white.rgb.x==1);
    snprintf(model.filename,sizeof(model.filename),"%s","con0.3do"); snprintf(top.mat_fpath,sizeof(top.mat_fpath),"%s","replaced.mat");
    assert(sithRender_PrepareThingLight(&white,&shot) && white.rgb.z==1);
    snprintf(top.mat_fpath,sizeof(top.mat_fpath),"%s","con0top.mat");jkPlayer_enableProjectileGlow=0;
    assert(sithRender_PrepareThingLight(&white,&shot) && white.rgb.y==1);
    jkPlayer_enableProjectileGlow=1;
    rdroid_curAcceleration=0;
    assert(sithRender_PrepareThingLight(&white,&shot) && white.rgb.x==1);
    rdroid_curAcceleration=1;
    jkPlayerInfo info={{0,0,1}}; shot.playerInfo=&info;
    sithRender_SetSaberLightColor(&white,&shot);
    assert(white.rgb.z>white.rgb.y);
}

static void testOrb(void)
{
    uint8_t data[]={1,2,1,99,99,1,0,1,99,99};
    tVBuffer buf={{{0},3,2,5},data};
    rdTexture tex={1,{&buf},1,0,0};
    rdTexinfo inf={{8,0},&tex};
    rdMaterial mat={"forcedstruct.mat",1,1,{&inf},&tex};
    rdSprite sprite={"forcedstruct_150.spr",{.material=&mat}};
    rdColormap cmp={0};cmp.colors[1]=(rdColor24){255,120,0};cmp.colors[2]=(rdColor24){255,255,255};
    cmp.colors[99]=(rdColor24){0,0,255};
    SithSector sec={&cmp};
    SithThing shot={.type=SITH_THING_WEAPON,.light=.4f,.sector=&sec,.renderData={RD_THING_SPRITE3,NULL,&sprite}};
    rdLight orb={{1,1,1},0};
    assert(sithRender_PrepareThingLight(&orb,&shot) && orb.intensity==.4f && orb.rgb.x>orb.rgb.y && orb.rgb.y>orb.rgb.z);
    cmp.colors[1]=(rdColor24){10,150,220};
    assert(sithRender_PrepareThingLight(&orb,&shot) && orb.rgb.z>orb.rgb.x && !locks && lockCount==1);
    uint16_t rgba1555[] = {0x83e0, 0x001f};
    tVBuffer custom={{{1},2,1,4},(uint8_t*)rgba1555};
    tex.texture_struct[0]=&custom;
    assert(sithRender_PrepareThingLight(&orb,&shot) && orb.rgb.y>orb.rgb.z && orb.rgb.y>orb.rgb.x);
    shot.light=0;
    assert(!sithRender_PrepareThingLight(&orb,&shot));
    shot.light=.4f;shot.type=0;
    orb.rgb=(rdVector3){1,1,1};
    assert(sithRender_PrepareThingLight(&orb,&shot) && orb.rgb.z==1);
}

/* The TDiR SE mod's own beams and auras are tinted by their model's name, and
 * only while its fighters are on: every other game keeps the plain light. */
static void testTdir(void)
{
    rdModel3 model = {.sizeMaterials=1};
    SithThing beam = {.type=SITH_THING_WEAPON,.light=.9f,.renderData={RD_THING_MODEL3,&model,NULL}};
    const struct { const char* file; int type; flex_t intensity; int tinted; } cases[] = {
        {"beamheadgreen0.3do",SITH_THING_WEAPON,.69f,1}, {"BEAMHEADGREEN4.3DO",SITH_THING_WEAPON,.9f,1},
        {"auragreen.3do",SITH_THING_COG,.46f,1}, {"beamheadgreen5.3do",SITH_THING_WEAPON,.9f,0},
        {"beamheadplaid0.3do",SITH_THING_WEAPON,.9f,0}, {"con0.3do",SITH_THING_WEAPON,.9f,0}, {"x",SITH_THING_WEAPON,.9f,0}
    };
    for (size_t i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        snprintf(model.filename,sizeof(model.filename),"%s",cases[i].file); beam.type=cases[i].type;
        for (jkTdir_active=0;jkTdir_active<2;++jkTdir_active) {
            const int tinted=jkTdir_active && cases[i].tinted;
            const flex_t want=tinted ? cases[i].intensity : .9f;
            rdLight l={{1,1,1},0};
            assert(sithRender_PrepareThingLight(&l,&beam) && l.intensity>want-.001f && l.intensity<want+.001f);
            assert(tinted ? l.rgb.y>l.rgb.x && l.rgb.y>l.rgb.z : l.rgb.x==1 && l.rgb.y==1 && l.rgb.z==1);
        }
    }
    jkTdir_active=0;
}

int main(void)
{
    testSolidBolts();
    testOrb();
    testTdir();
    puts("projectile glow tests passed");
    return 0;
}
