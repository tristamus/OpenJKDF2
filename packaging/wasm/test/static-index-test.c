// Regression tests for static-world (0x8000) template and COG indices in
// multiplayer create messages and full thing descriptions:
// 1. sithDSSThing_ProcessCreateThing and sithDSSThing_ProcessMOTSNew1 read the
//    template index unsigned, so a template from static.jkl resolves on the
//    receiving peer instead of being sign-extended and dropped.
// 2. sithDSSThing_ProcessFullDescription keeps static-world pCog / pCaptureCog
//    links (join sync and savegame restore) and still maps -1 to NULL.
// 3. The first parsed static template resolves. The 0xffff sentinel, level
//    index zero and out-of-range static indices still resolve to nothing.
//
// Run from the top of the source tree:
//   sh packaging/wasm/test/static-index-test.sh

#include "Dss/sithMulti.h"
#include "Dss/sithDSS.h"
#include "Dss/sithDSSThing.h"
#include "Gameplay/sithDuelState.h"
#include "World/sithThing.h"
#include "World/sithSector.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s (%s)\n", __FILE__, __LINE__, msg, #cond); \
        g_failures++; \
    } \
} while (0)

// ---- Minimal world, network capture, and stubs for extracted production code ----

#define MAX_TEST_THINGS 32
#define MAX_SENT_MSGS 64

typedef struct SentRecord
{
    SithMessage msg;
    int toId;
    int outstream;
    int reliable;
} SentRecord;

static SithWorld g_curWorld;
static SithWorld g_staticWorld;
SithWorld *sithWorld_g_pCurrentWorld = &g_curWorld;
SithWorld *sithWorld_g_pStaticWorld = &g_staticWorld;

static SithThing g_things[MAX_TEST_THINGS];
static SithThing g_curTemplates[8];
static SithThing g_staticTemplates[8];
static sithCog g_curCogs[8];
static sithCog g_staticCogs[8];
static SithSector g_sectors[4];

int32_t sithNet_things[MAX_TEST_THINGS + 2];
uint32_t sithNet_thingsIdx = 0;

int sithNet_isMulti = 1;
int sithNet_isServer = 0;
int sithComm_version = 6;
int Main_bMotsCompat = 0;
int g_submodeFlags = 0;
int stdComm_WSRelay_bViewer = 0;
int playerThingIdx = 0;
SithThing *sithPlayer_g_pLocalPlayerThing = NULL;
SithPlayer jkPlayer_playerInfos[32];
SithMessage sithComm_netMsgTmp;


static SentRecord g_sent[MAX_SENT_MSGS];
static int g_sentCount = 0;
static int g_createAtPosCalls = 0;
static int g_createMarkerCalls = 0;

static void clear_sent(void)
{
    g_sentCount = 0;
    memset(g_sent, 0, sizeof(g_sent));
}

int sithComm_SendMsgToPlayer(SithMessage *pMsg, int idTo, int outstream, int dwDPFlags)
{
    if (g_sentCount < MAX_SENT_MSGS)
    {
        g_sent[g_sentCount].msg = *pMsg;
        g_sent[g_sentCount].toId = idTo;
        g_sent[g_sentCount].outstream = outstream;
        g_sent[g_sentCount].reliable = dwDPFlags;
        g_sentCount++;
    }
    return 1;
}

static int sithDuelCombat_Phase(const SithThing *p) { (void)p; return 0; }
SithSector *sithSector_GetPtrFromIdx(int id)
{
    if (id < 0 || id >= 4) return NULL;
    return &g_sectors[id];
}
void sithThing_SetSector(SithThing *p, SithSector *s, int bNotify)
{
    (void)bNotify;
    if (p) p->sector = s;
}
void sithThing_FreeThing(SithThing *p)
{
    p->sector = NULL;
    p->type = SITH_THING_FREE;
    p->signature = 0;
    p->guid = -1;
}
int sithThing_Reset(SithThing *p)
{
    int idx = p->idx;
    memset(p, 0, sizeof(*p));
    p->idx = idx;
    return 1;
}
SithThing *sithThing_SetThingBasedOn(SithThing *dst, SithThing *tpl)
{
    int idx = dst->idx;
    int guid = dst->guid;
    int sig = dst->signature;
    *dst = *tpl;
    dst->idx = idx;
    dst->guid = guid;
    dst->signature = sig;
    dst->pTemplate = tpl;
    return dst;
}
static SithThing *alloc_thing_slot(SithThing *pTpl, SithSector *pSec, const rdVector3 *pos)
{
    for (int i = 4; i < MAX_TEST_THINGS; i++)
    {
        if (g_things[i].type == SITH_THING_FREE)
        {
            SithThing *t = &g_things[i];
            sithThing_Reset(t);
            t->idx = i;
            t->signature = 1000 + i;
            sithThing_SetThingBasedOn(t, pTpl);
            if (pos) t->position = *pos;
            t->sector = pSec;
            if (g_curWorld.numThings < i)
                g_curWorld.numThings = i;
            return t;
        }
    }
    return NULL;
}
SithThing *sithThing_CreateThingAtPos(SithThing *pTpl, const rdVector3 *pos, const rdMatrix34 *orient, SithSector *pSector, SithThing *pParent)
{
    (void)orient; (void)pParent;
    g_createAtPosCalls++;
    return alloc_thing_slot(pTpl, pSector, pos);
}
SithThing *sithThing_CreateThing(SithThing *pTpl, SithThing *pMarker)
{
    g_createMarkerCalls++;
    return alloc_thing_slot(pTpl, pMarker ? pMarker->sector : &g_sectors[0], pMarker ? &pMarker->position : NULL);
}
// ProcessFullDescription frees an occupied slot first; these tests only fill free ones.
void sithThing_RemoveThing(SithThing *p) { sithThing_FreeThing(p); }
int sithThing_SetThingModel(SithThing *p, rdModel3 *m) { (void)p; (void)m; return 1; }
rdModel3 *sithModel_Load(const char *f, int a) { (void)f; (void)a; return NULL; }
void sithThing_Initialize(SithThing *p) { (void)p; }

#define _memcmp memcmp
#define _strncpy strncpy
#define stdPlatform_Printf(...) ((void)0)
#undef SITH_ASSERTREL
#undef SITH_ALLOC
#undef SITH_FREE
#define SITH_ASSERTREL(x) ((void)0)
#define SITH_ALLOC malloc
#define SITH_FREE free
#define sithInterp_Snap(...) ((void)0)
#define sithPuppet_ResetTrack(...) ((void)0)
#define sithPuppet_SetArmedMode(...) ((void)0)
#define sithPuppet_SetMoveMode(...) ((void)0)
#define sithPlayer_debug_loadauto(...) ((void)0)

#undef rdVector_Zero3
#undef rdVector_Copy3
#undef rdVector_Add3Acc
#undef rdVector_Scale3
#undef rdVector_ScaleAdd3Acc
#undef rdVector_IsZero3
#undef rdVector_Normalize3
#undef rdVector_Dot3
#undef rdMatrix_Copy34
#undef rdMatrix_Normalize34
#undef rdMatrix_ExtractAngles34
#undef rdMatrix_BuildRotate34
#undef rdMatrix_TransformVector34

#define rdVector_Zero3(v) do { (v)->x = 0; (v)->y = 0; (v)->z = 0; } while (0)
#define rdVector_Copy3(d, s) (*(d) = *(s))
#define rdVector_Add3Acc(d, s) do { (d)->x += (s)->x; (d)->y += (s)->y; (d)->z += (s)->z; } while (0)
#define rdVector_Scale3(d, s, k) do { (d)->x = (s)->x * (k); (d)->y = (s)->y * (k); (d)->z = (s)->z * (k); } while (0)
#define rdVector_ScaleAdd3Acc(d, s, k) do { (d)->x += (s)->x * (k); (d)->y += (s)->y * (k); (d)->z += (s)->z * (k); } while (0)
#define rdVector_IsZero3(v) ((v)->x == 0.0f && (v)->y == 0.0f && (v)->z == 0.0f)
flex_t rdVector_Normalize3(rdVector3 *out, const rdVector3 *in)
{
    flex_t len = sqrtf(in->x * in->x + in->y * in->y + in->z * in->z);
    if (len > 0.0f) { out->x = in->x / len; out->y = in->y / len; out->z = in->z / len; }
    else { out->x = out->y = out->z = 0.0f; }
    return len;
}
flex_t rdVector_Dot3(const rdVector3 *a, const rdVector3 *b)
{
    return a->x * b->x + a->y * b->y + a->z * b->z;
}
#define rdMatrix_Copy34(d, s) (*(d) = *(s))
#define rdMatrix_Normalize34(m) ((void)(m))
#define rdMatrix_ExtractAngles34(m, v) rdVector_Zero3(v)
#define rdMatrix_BuildRotate34(m, v) do { memset((m), 0, sizeof(*(m))); (m)->rvec.x = (m)->lvec.y = (m)->uvec.z = 1.0f; (void)(v); } while (0)
#define rdMatrix_BuildFromLook34(m, v) rdMatrix_BuildRotate34((m), (v))
#define rdMatrix_TransformVector34(o, i, m) do { *(o) = *(i); (void)(m); } while (0)
#define rdVector_IsZero3(v) ((v)->x == 0.0f && (v)->y == 0.0f && (v)->z == 0.0f)
#define rdVector_Normalize3Acc(v) ((void)(v))

#include "static-index-code.inc"

static void reset_world(void)
{
    memset(&g_curWorld, 0, sizeof(g_curWorld));
    memset(&g_staticWorld, 0, sizeof(g_staticWorld));
    memset(g_things, 0, sizeof(g_things));
    memset(g_curTemplates, 0, sizeof(g_curTemplates));
    memset(g_staticTemplates, 0, sizeof(g_staticTemplates));
    memset(g_curCogs, 0, sizeof(g_curCogs));
    memset(g_staticCogs, 0, sizeof(g_staticCogs));
    memset(g_sectors, 0, sizeof(g_sectors));
    memset(jkPlayer_playerInfos, 0, sizeof(jkPlayer_playerInfos));
    memset(&sithComm_netMsgTmp, 0, sizeof(sithComm_netMsgTmp));

    g_curWorld.aThings = g_things;
    g_curWorld.numThingsLoaded = MAX_TEST_THINGS;
    g_curWorld.numThings = 3;
    g_curWorld.aThingTemplates = g_curTemplates;
    g_curWorld.numThingTemplates = 8;
    g_curWorld.aCogs = g_curCogs;
    g_curWorld.numCogs = 8;

    g_staticWorld.aThingTemplates = g_staticTemplates;
    g_staticWorld.numThingTemplates = 8;
    g_staticWorld.aCogs = g_staticCogs;
    g_staticWorld.numCogs = 8;

    for (int i = 0; i < MAX_TEST_THINGS; i++)
    {
        g_things[i].idx = i;
        g_things[i].guid = -1;
    }
    for (int i = 0; i < 4; i++)
        g_sectors[i].id = i;
    for (int i = 0; i < 8; i++)
    {
        g_curTemplates[i].idx = i;
        g_staticTemplates[i].idx = 0x8000 | i;
        g_curCogs[i].idx = i;
        g_staticCogs[i].idx = 0x8000 | i;
    }

    // Template 1: +backpack (collide=1, timer=30s, SITH_ITEM_BACKPACK, no RESPAWN_MP)
    g_curTemplates[1].type = SITH_THING_ITEM;
    g_curTemplates[1].moveType = SITH_MT_PHYSICS;
    g_curTemplates[1].collide = SITH_COLLIDE_SPHERE;
    g_curTemplates[1].flags = SITH_TF_CAPTURED;
    g_curTemplates[1].msecLifeLeft = 30000;
    g_curTemplates[1].itemParams.flags = SITH_ITEM_BACKPACK;
    g_curTemplates[1].pCog = &g_curCogs[1];

    // Template 2: +fpstrifle (collide=0, timer=4s, no RESPAWN_MP)
    g_curTemplates[2].type = SITH_THING_ITEM;
    g_curTemplates[2].moveType = SITH_MT_PHYSICS;
    g_curTemplates[2].collide = SITH_COLLIDE_NONE;
    g_curTemplates[2].flags = SITH_TF_CAPTURED;
    g_curTemplates[2].msecLifeLeft = 4000;
    g_curTemplates[2].itemParams.flags = 0;
    g_curTemplates[2].pCog = &g_curCogs[2];

    // Template 3: respawning item (for negative checks)
    g_curTemplates[3].type = SITH_THING_ITEM;
    g_curTemplates[3].moveType = SITH_MT_PHYSICS;
    g_curTemplates[3].collide = SITH_COLLIDE_SPHERE;
    g_curTemplates[3].flags = SITH_TF_CAPTURED;
    g_curTemplates[3].msecLifeLeft = 30000;
    g_curTemplates[3].itemParams.flags = SITH_ITEM_RESPAWN_MP;
    g_curTemplates[3].pCog = &g_curCogs[3];

    // Static-world template 0x8002
    g_staticTemplates[2].type = SITH_THING_ITEM;
    g_staticTemplates[2].moveType = SITH_MT_PHYSICS;
    g_staticTemplates[2].collide = SITH_COLLIDE_SPHERE;
    g_staticTemplates[2].flags = SITH_TF_CAPTURED;
    g_staticTemplates[2].msecLifeLeft = 30000;
    g_staticTemplates[2].itemParams.flags = SITH_ITEM_BACKPACK;
    g_staticTemplates[2].pCog = &g_staticCogs[3];

    // Players in slots 0..2
    for (int p = 0; p < 3; p++)
    {
        g_things[p].type = SITH_THING_PLAYER;
        g_things[p].guid = p;
        g_things[p].sector = &g_sectors[0];
        g_things[p].actorParams.pPlayer = &jkPlayer_playerInfos[p];
        jkPlayer_playerInfos[p].flags = 1;
        jkPlayer_playerInfos[p].playerNetId = (uint32_t)(p + 1);
        jkPlayer_playerInfos[p].pLocalPlayer = &g_things[p];
    }

    sithNet_isMulti = 1;
    sithNet_isServer = 0;
    Main_bMotsCompat = 0;
    g_submodeFlags = 0;
    sithNet_thingsIdx = 0;
    g_createAtPosCalls = 0;
    g_createMarkerCalls = 0;
    clear_sent();
}




static SithMessage build_create_marker(int tplIdx, int markerGuid, int newGuid)
{
    NETMSG_START;
    NETMSG_PUSHS16((int16_t)tplIdx);
    NETMSG_PUSHS32(markerGuid);
    NETMSG_PUSHS32(newGuid);
    NETMSG_END(DSS_CREATETHING);
    SithMessage m = sithComm_netMsgTmp;
    m.netMsg.idx = 2;
    return m;
}

// 1: DSS_CREATETHING from a static-world template
static void test_create_thing_static_template(void)
{
    reset_world();
    sithNet_isServer = 0;

    // 1a: marker form, built by the production sender from a static template
    SithThing tmp = g_staticTemplates[2];
    tmp.guid = 0x00020040;
    clear_sent();
    sithDSSThing_CreateThing(&g_staticTemplates[2], &tmp, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage createStatic = g_sent[0].msg;
    createStatic.netMsg.idx = 2;
    CHECK(sithDSSThing_ProcessCreateThing(&createStatic) == 1 && sithThing_GetGuidThing(0x00020040) != NULL,
          "ProcessCreateThing resolves 0x8000 static-world template index");
    CHECK(sithThing_GetGuidThing(0x00020040) && sithThing_GetGuidThing(0x00020040)->pTemplate == &g_staticTemplates[2],
          "created thing is based on the static-world template");

    // 1b: position form (CreateThingAtPos) from a static template
    rdVector3 pos = {2, 3, 4}, rot = {0, 90, 0};
    SithThing tmp2 = g_staticTemplates[2];
    tmp2.guid = 0x00020041;
    clear_sent();
    sithDSSThing_CreateThing(&g_staticTemplates[2], &tmp2, NULL, &g_sectors[1], &pos, &rot, 255, 1);
    SithMessage createAtPos = g_sent[0].msg;
    createAtPos.netMsg.idx = 2;
    CHECK(sithDSSThing_ProcessCreateThing(&createAtPos) == 1, "ProcessCreateThing accepts a static template at a position");
    SithThing *atPos = sithThing_GetGuidThing(0x00020041);
    CHECK(g_createAtPosCalls == 1, "receiver creates one thing through the position form");
    CHECK(atPos && atPos->sector == &g_sectors[1] && atPos->position.x == 2 && atPos->position.y == 3 && atPos->position.z == 4,
          "static-template thing is created at the sent position and sector under the sent GUID");

    // 1c: level-world template indices are unchanged
    SithMessage createLevel = build_create_marker(1, 1, 0x00020042);
    CHECK(sithDSSThing_ProcessCreateThing(&createLevel) == 1 && sithThing_GetGuidThing(0x00020042)
          && sithThing_GetGuidThing(0x00020042)->pTemplate == &g_curTemplates[1],
          "level-world template index still resolves to the level template");

    // The parser stores the first successful static definition at slot zero.
    g_staticTemplates[0] = g_staticTemplates[2];
    g_staticTemplates[0].idx = 0x8000;
    g_createMarkerCalls = 0;
    SithMessage createNone = build_create_marker(0xffff, 1, 0x00020043);
    SithMessage createSlot0 = build_create_marker(0x8000, 1, 0x00020044);
    SithMessage createRange = build_create_marker(0x8009, 1, 0x00020045);
    CHECK(sithDSSThing_ProcessCreateThing(&createNone) == 0 && sithDSSThing_ProcessCreateThing(&createRange) == 0
          && !sithTemplate_GetTemplateByIndex(0) && g_createMarkerCalls == 0,
          "sentinel, ordinary zero and out-of-range static indices create nothing");
    CHECK(sithDSSThing_ProcessCreateThing(&createSlot0) == 1 && sithThing_GetGuidThing(0x00020044)
          && sithThing_GetGuidThing(0x00020044)->pTemplate == &g_staticTemplates[0],
          "a peer can create the first static template");
}

// 2: DSS_MOTS_NEW_1 (CreateThingAtPosOwner) from a static-world template
static void test_motsnew1_static_template(void)
{
    reset_world();
    Main_bMotsCompat = 1;
    sithNet_isServer = 0;
    {
        NETMSG_START;
        NETMSG_PUSHS16((int16_t)0x8002); // static template
        NETMSG_PUSHS32(1);               // marker guid (g_things[1])
        NETMSG_PUSHS32(0x00020061);      // new GUID
        NETMSG_END(DSS_MOTS_NEW_1);
    }
    SithMessage mots = sithComm_netMsgTmp;
    mots.netMsg.idx = 2;
    CHECK(sithDSSThing_ProcessMOTSNew1(&mots) == 1 && sithThing_GetGuidThing(0x00020061)
          && sithThing_GetGuidThing(0x00020061)->pTemplate == &g_staticTemplates[2],
          "ProcessMOTSNew1 resolves 0x8002 static template");
}

static int full_description(int thingIdx, int cogIdx, int capCogIdx)
{
    NETMSG_START;
    NETMSG_PUSHS16(thingIdx);          // idx
    NETMSG_PUSHS16(SITH_THING_ITEM);   // type
    NETMSG_PUSHS16((int16_t)0x8002);   // template
    NETMSG_PUSHS32(555);               // signature
    NETMSG_PUSHS32(0x00020050 + thingIdx); // guid
    rdVector3 z = {0, 0, 0}, rx = {1, 0, 0}, ly = {0, 1, 0}, uz = {0, 0, 1};
    NETMSG_PUSHVEC3(z);
    NETMSG_PUSHVEC3(rx);
    NETMSG_PUSHVEC3(ly);
    NETMSG_PUSHVEC3(uz);
    NETMSG_PUSHS16(0);                 // sector
    NETMSG_PUSHU32(SITH_TF_CAPTURED);  // flags
    NETMSG_PUSHS32(30000);             // msecLifeLeft
    NETMSG_PUSHS32(0);                 // timer
    NETMSG_PUSHS32(0);                 // msecNextPulseTime
    NETMSG_PUSHS32(0);                 // msecPulseInterval
    NETMSG_PUSHF32(0.0f);              // userval
    NETMSG_PUSHU8(0);                  // curGeoMode
    NETMSG_PUSHS16(SITH_COLLIDE_SPHERE); // collide
    NETMSG_PUSHF32(0.1f);              // collideSize
    NETMSG_PUSHF32(0.0f);              // light
    NETMSG_PUSHU32(0);                 // jkFlags
    NETMSG_PUSHS16((int16_t)cogIdx);   // pCog->idx
    NETMSG_PUSHS16((int16_t)capCogIdx); // pCaptureCog->idx
    NETMSG_PUSHU32(0);                 // physics flags
    NETMSG_PUSHVEC3(z);                // vel
    NETMSG_PUSHVEC3(z);                // angvel
    NETMSG_END(DSS_THINGFULLDESC);
    sithComm_netMsgTmp.netMsg.idx = 1;
    return sithDSSThing_ProcessFullDescription(&sithComm_netMsgTmp);
}

// 3: static-world COG links in a full thing description (join sync, savegame restore)
static void test_full_description_static_cogs(void)
{
    reset_world();
    sithNet_isServer = 0;
    g_submodeFlags = 8; // synchronizing

    CHECK(full_description(6, 0x8003, -1) == 1, "ProcessFullDescription succeeds with static-world pCog");
    CHECK(g_things[6].pCog == &g_staticCogs[3],
          "ProcessFullDescription resolves 0x8000 static-world pCog instead of NULL");
    CHECK(g_things[6].pCaptureCog == NULL, "ProcessFullDescription keeps -1 pCaptureCog as NULL");

    CHECK(full_description(7, 2, 0x8005) == 1 && g_things[7].pCog == &g_curCogs[2] && g_things[7].pCaptureCog == &g_staticCogs[5],
          "level-world pCog is unchanged and a static-world pCaptureCog resolves");

    CHECK(full_description(8, -1, 0x8009) == 1 && g_things[8].pCog == NULL && g_things[8].pCaptureCog == NULL,
          "-1 pCog stays NULL and an out-of-range static COG index resolves to NULL");
}

int main(void)
{
    test_create_thing_static_template();
    test_motsnew1_static_template();
    test_full_description_static_cogs();

    if (g_failures)
    {
        fprintf(stderr, "FAIL: %d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("PASS: %d checks, 0 failed\n", g_checks);
    return 0;
}
