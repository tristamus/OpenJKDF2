// Regression tests for multiplayer ghost backpacks and Force-Pulled guns:
// 1. 150 Hz multi-step out-of-sector destruction dropping SetCollideType(1) and
//    leaving collide==0 pulled guns / host backpacks stranded on peers, plus
//    evicting freed slots from sithNet_aSyncThings[].
// 2. Late/duplicate DSS_SYNCTHING clearing SITH_TF_DESTROYED and resurrecting
//    taken/expired backpacks and pulled guns.
// 3. Out-of-order DSS_TAKEITEM2 / DSS_DESTROYTHING / DSS_SYNCTHING(DESTROYED)
//    arriving before DSS_CREATETHING (direct joiner-to-joiner links), plus
//    duplicate DSS_CREATETHING GUID protection and player-slot reset.
// 4. sithItem_DestroyItem host expiry (DSS_DESTROYTHING without clobbering the
//    reliable slot, no 3s extension of unpickupable collide==0 items) and
//    client orphan-expiry fallback for dynamic non-respawning items.
// 5. sithDSSThing_ProcessTake / sithDSSThing_Take stale-item cleanup (broadcast
//    for destroyed dynamic items, deferred pickups, state sync for disabled items, safe
//    host take fallback).
//
// Run from the top of the source tree:
//   sh packaging/wasm/test/ghost-items-test.sh

#include "Dss/sithMulti.h"
#include "Dss/sithDSS.h"
#include "Dss/sithDSSThing.h"
#include "Gameplay/sithDuelState.h"
#include "World/sithThing.h"
#include "World/sithItem.h"
#include "World/sithSector.h"
#include "World/sithSurface.h"
#include "AI/sithAI.h"
#include "Engine/sithCollision.h"
#include "Engine/sithPhysics.h"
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
static SithThing *g_syncThings[SITH_MAX_SYNC_THINGS];
static int g_syncFlags[SITH_MAX_SYNC_THINGS];

SithThing **sithNet_aSyncThings = g_syncThings;
int *sithNet_aSyncFlags = g_syncFlags;
int32_t sithNet_syncIdx = 0;
int32_t sithNet_things[MAX_TEST_THINGS + 2];
uint32_t sithNet_thingsIdx = 0;

int sithNet_isMulti = 1;
int sithNet_isServer = 0;
int sithNet_serverNetId = 1;
int sithMessage_g_outputstream = 1;
int sithComm_version = 6;
int Main_bMotsCompat = 0;
int g_submodeFlags = 0;
int g_debugmodeFlags = 0;
int sithMulti_multiModeFlags = 0;
int stdComm_WSRelay_bViewer = 0;
int sithPlayer_bNoClippingRend = 0;
int sithCollision_initted = 1;
int sithCollision_bDebugCollide = 0;
int sithCollision_dword_8B4BE4 = 0;
uint32_t jkPlayer_currentTickIdx = 100;
uint32_t jkPlayer_maxPlayers = 4;
int playerThingIdx = 0;
flex_t sithTime_g_frameTimeFlex = (flex_t)(1.0 / 150.0);
SithThing *sithPlayer_g_pLocalPlayerThing = NULL;
SithPlayer jkPlayer_playerInfos[32];
SithMessage sithComm_netMsgTmp;

SithCollideResult sithCollision_collisionHandlers[144];
sithCollisionHitHandler_t sithCollision_aThingSurfaceCollideResults[12];

static SentRecord g_sent[MAX_SENT_MSGS];
static int g_sentCount = 0;
static int g_sphereInSectorReturn = 1;
static SithSector *g_sphereInSectorOnly = NULL; // when set, only this sector contains anything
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
int sithThing_ValidateThingPointer(SithThing *p) { return p != NULL; }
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
void sithThing_ExitSector(SithThing *p)
{
    if (p) p->sector = NULL;
}
void sithThing_SetPositionAndOrient(SithThing *p, rdVector3 *pos, rdMatrix34 *orient)
{
    if (p && pos) p->position = *pos;
    if (p && orient) p->orient = *orient;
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
void sithMulti_RemoveStaticThing(int guid) { (void)guid; }
void sithCog_ThingSendMessage(SithThing *pThing, SithThing *pSrc, int msg)
{
    (void)pThing; (void)pSrc; (void)msg;
}
int sithIntersect_IsSphereInSector(const rdVector3 *pos, flex_t radius, SithSector *sector)
{
    (void)pos; (void)radius;
    if (g_sphereInSectorOnly)
        return sector == g_sphereInSectorOnly;
    return g_sphereInSectorReturn;
}
flex_t sithCollision_SearchForCollisions(SithSector *pSec, SithThing *pThing, const rdVector3 *s, const rdVector3 *n, flex_t d, flex_t r, int f)
{
    (void)pSec; (void)pThing; (void)s; (void)n; (void)r; (void)f;
    return d;
}
SithCollision *sithCollision_PopStack(void) { return NULL; }
void sithCollision_DecreaseStackLevel(void) {}
int sithCollision_HandleThingHitSurface(SithThing *p, SithSurface *s, SithCollision *c) { (void)p; (void)s; (void)c; return 0; }
void sithPhysics_ResetThingMovement(SithThing *p)
{
    memset(&p->physicsParams.vel, 0, sizeof(p->physicsParams.vel));
    memset(&p->field_268, 0, sizeof(p->field_268));
}
void sithPhysics_FindFloor(SithThing *p, int b) { (void)p; (void)b; }
void sithDSSThing_FullDescription(SithThing *p, int to, int out) { (void)p; (void)to; (void)out; }
void sithDSS_AIStatus(SithAIControlBlock *a, int to, int out) { (void)a; (void)to; (void)out; }
void sithDSS_PuppetStatus(SithThing *p, int to, int out) { (void)p; (void)to; (void)out; }
int sithThing_SetThingModel(SithThing *p, rdModel3 *m) { (void)p; (void)m; return 1; }
rdModel3 *sithModel_Load(const char *f, int a) { (void)f; (void)a; return NULL; }
void sithThing_Initialize(SithThing *p) { (void)p; }
void sithCog_SurfaceSendMessage(SithSurface *s, SithThing *p, int m) { (void)s; (void)p; (void)m; }
flex_t sithThing_DamageThing(SithThing *v, SithThing *s, flex_t d, int t) { (void)v; (void)s; (void)d; (void)t; return 0; }

#define _frand() (0.5f)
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
#define stdComm_WSRelay_SendOwnPos(...) (0)
#define stdMath_ClipNearZero(v) (fabs((double)(v)) < 1e-6 ? 0.0f : (v))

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

static uint32_t g_packetClock;
#define stdPlatform_GetTimeMsec() g_packetClock
#include "ghost-items-code.inc"
#undef stdPlatform_GetTimeMsec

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
    sithMessage_g_outputstream = 1;
    Main_bMotsCompat = 0;
    g_submodeFlags = 0;
    jkPlayer_currentTickIdx = 100;
    g_packetClock = 1000;
    sithNet_syncIdx = 0;
    sithNet_thingsIdx = 0;
    g_sphereInSectorReturn = 1;
    g_sphereInSectorOnly = NULL;
    g_createAtPosCalls = 0;
    g_createMarkerCalls = 0;
    clear_sent();
#ifdef HAS_REMOVED_GUID_TOMBSTONES
    sithDSSThing_ResetRemovedGuids();
#endif
}

static int find_sent_destroy(int guid, int *outToId)
{
    for (int i = 0; i < g_sentCount; i++)
    {
        if (g_sent[i].msg.netMsg.cogMsgId == DSS_DESTROYTHING && g_sent[i].msg.pktData[0] == guid)
        {
            if (outToId) *outToId = g_sent[i].toId;
            return 1;
        }
    }
    return 0;
}

static int find_sent_sync(int guid, int *outToId)
{
    for (int i = 0; i < g_sentCount; i++)
    {
        if (g_sent[i].msg.netMsg.cogMsgId == DSS_SYNCTHING && g_sent[i].msg.pktData[0] == guid)
        {
            if (outToId) *outToId = g_sent[i].toId;
            return 1;
        }
    }
    return 0;
}

// Scenario 1: Pulled gun exits sector during collide==0 flight; at t=0.20s under
// 150 Hz multi-step physics, timer 24 sets collide=1 and queues SYNC_STATE,
// step 0 destroys it out-of-sector, step 1 removes it before sithThing_SyncThings.
static void test_pulled_gun_multistep_out_of_sector(void)
{
    reset_world();
    sithNet_isServer = 0; // Victim is a joiner (slot 1 owns pulled gun 0x00020001)
    playerThingIdx = 1;
    SithThing *gun = alloc_thing_slot(&g_curTemplates[2], &g_sectors[0], &(rdVector3){1, 0, 0});
    gun->guid = 0x00020001;
    gun->flags = SITH_TF_CAPTURED; // creator-owned, NOT SITH_TF_INVULN
    gun->collide = SITH_COLLIDE_NONE;
    gun->msecLifeLeft = 4000;

    // Step 0: kyle.cog timer 24 sets collide=1 and queues SYNC_STATE
    gun->collide = SITH_COLLIDE_SPHERE;
    sithThing_SyncThing(gun, SITHTHING_SYNC_STATE);
    CHECK(sithNet_syncIdx == 1, "pulled gun queued in sithNet_aSyncThings");

    // Step 0: gun's position is now outside its sector
    g_sphereInSectorReturn = 0;
    rdVector3 dir = {1, 0, 0};
    sithCollision_MoveThing(gun, &dir, 0.02f, 0);
    CHECK((gun->flags & SITH_TF_DESTROYED) != 0, "out-of-sector pulled gun marked SITH_TF_DESTROYED");

    // Step 1 (same 60 FPS frame, before sithMulti_Update): sithThing_Update removes it
    int gunIdx = gun->idx;
    sithThing_RemoveThing(gun);

    // Another thing reuses the freed slot in step 1 before end-of-frame SyncThings
    SithThing *reused = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){5, 5, 5});
    reused->guid = 0x00020099;
    CHECK(reused->idx == gunIdx, "slot reused in same frame before SyncThings");

    // End of frame: sithMulti_Update -> sithThing_SyncThings
    sithThing_SyncThings();

    int toId = 0;
    CHECK(find_sent_destroy(0x00020001, &toId) && toId == -1,
          "creator broadcasts DSS_DESTROYTHING for out-of-sector pulled gun");
    CHECK(!find_sent_sync(0x00020099, NULL),
          "freed thing evicted from sithNet_aSyncThings so reused slot is not falsely synced");
}

// Scenario 2: Host out-of-sector backpack broadcasts DSS_DESTROYTHING;
// non-owner client and static respawning item do NOT broadcast.
static void test_host_out_of_sector_backpack_and_guards(void)
{
    // 2a: Host backpack out-of-sector -> broadcasts DSS_DESTROYTHING
    reset_world();
    sithNet_isServer = 1;
    SithThing *bp = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){1, 0, 0});
    bp->guid = 0x00020002;
    bp->flags = SITH_TF_CAPTURED | SITH_TF_INVULN;
    g_sphereInSectorReturn = 0;
    rdVector3 dir = {0, 0, -1};
    sithCollision_MoveThing(bp, &dir, 0.02f, 0);
    int toId = 0;
    CHECK((bp->flags & SITH_TF_DESTROYED) != 0, "host out-of-sector backpack destroyed");
    CHECK(find_sent_destroy(0x00020002, &toId) && toId == -1,
          "host broadcasts DSS_DESTROYTHING for out-of-sector backpack");

    // 2b: Non-owner client (SITH_TF_INVULN) must NOT broadcast DSS_DESTROYTHING
    reset_world();
    sithNet_isServer = 0;
    playerThingIdx = 1;
    SithThing *remoteBp = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){1, 0, 0});
    remoteBp->guid = 0x00030002;
    remoteBp->flags = SITH_TF_CAPTURED | SITH_TF_INVULN;
    g_sphereInSectorReturn = 0;
    sithCollision_MoveThing(remoteBp, &dir, 0.02f, 0);
    CHECK(!find_sent_destroy(0x00030002, NULL),
          "non-owner client does not broadcast DSS_DESTROYTHING for remote item");
    CHECK((remoteBp->flags & SITH_TF_DESTROYED) == 0 && remoteBp->type == SITH_THING_ITEM,
          "bystander keeps its copy of a remote pickup that left its sector");
    CHECK(remoteBp->position.x == 1 && remoteBp->position.z == 0 && remoteBp->sector == &g_sectors[0],
          "bystander's pickup is put back where the step started");

    // 2c: Late-joined host-created item (no SITH_TF_INVULN on late join) must NOT broadcast from non-owner client
    reset_world();
    sithNet_isServer = 0;
    playerThingIdx = 1;
    SithThing *lateHostBp = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){1, 0, 0});
    lateHostBp->guid = 0x00010002; // host (slot 0) created it
    lateHostBp->flags = SITH_TF_CAPTURED; // FullDescription copied host flags without SITH_TF_INVULN
    g_sphereInSectorReturn = 0;
    sithCollision_MoveThing(lateHostBp, &dir, 0.02f, 0);
    CHECK(!find_sent_destroy(0x00010002, NULL),
          "non-owner client does not broadcast DSS_DESTROYTHING for late-joined host item without SITH_TF_INVULN");

    // 2c': Bystander's pulled gun is still outside its sector after the step is undone
    // (it flew through a wall while collide==0): it returns to where it was created.
    reset_world();
    sithNet_isServer = 0;
    playerThingIdx = 1;
    SithThing *strayGun = alloc_thing_slot(&g_curTemplates[2], &g_sectors[0], &(rdVector3){9, 9, 9});
    strayGun->guid = 0x00030003;
    strayGun->flags = SITH_TF_CAPTURED | SITH_TF_INVULN;
    strayGun->collide = SITH_COLLIDE_SPHERE;
    strayGun->itemParams.position = (rdVector3){2, 3, 4};
    strayGun->itemParams.sector = &g_sectors[1];
    strayGun->physicsParams.vel = (rdVector3){5, 0, 0};
    g_sphereInSectorOnly = &g_sectors[1]; // only the spawn sector contains anything
    sithCollision_MoveThing(strayGun, &dir, 0.02f, 0);
    CHECK((strayGun->flags & SITH_TF_DESTROYED) == 0 && !find_sent_destroy(0x00030003, NULL),
          "bystander keeps a pulled gun that is outside its sector and does not broadcast");
    CHECK(strayGun->sector == &g_sectors[1] && strayGun->position.x == 2 && strayGun->position.y == 3 && strayGun->position.z == 4,
          "bystander's stray pulled gun returns to where it was created");
    CHECK(strayGun->physicsParams.vel.x == 0,
          "returned pickup is stopped");

    // 2c'': No valid spawn point either: the bystander still keeps its copy.
    reset_world();
    sithNet_isServer = 0;
    playerThingIdx = 1;
    SithThing *lostGun = alloc_thing_slot(&g_curTemplates[2], &g_sectors[0], &(rdVector3){9, 9, 9});
    lostGun->guid = 0x00030004;
    lostGun->collide = SITH_COLLIDE_SPHERE;
    g_sphereInSectorReturn = 0;
    sithCollision_MoveThing(lostGun, &dir, 0.02f, 0);
    CHECK((lostGun->flags & SITH_TF_DESTROYED) == 0 && lostGun->sector == &g_sectors[0] && !find_sent_destroy(0x00030004, NULL),
          "bystander keeps a pickup with no valid spawn point");

    // 2c''': A bystander still destroys its own out-of-sector things that are not pickups.
    reset_world();
    sithNet_isServer = 0;
    playerThingIdx = 1;
    SithThing *debris = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){1, 0, 0});
    debris->guid = 0x00030005;
    debris->type = SITH_THING_DEBRIS;
    g_sphereInSectorReturn = 0;
    sithCollision_MoveThing(debris, &dir, 0.02f, 0);
    CHECK((debris->flags & SITH_TF_DESTROYED) != 0 && !find_sent_destroy(0x00030005, NULL),
          "non-pickup things are still destroyed locally when they leave their sector");

    // 2d: Static respawning powerup must NOT broadcast DSS_DESTROYTHING
    reset_world();
    sithNet_isServer = 1;
    SithThing *staticPow = alloc_thing_slot(&g_curTemplates[3], &g_sectors[0], &(rdVector3){1, 0, 0});
    staticPow->guid = 10; // static guid
    g_sphereInSectorReturn = 0;
    sithCollision_MoveThing(staticPow, &dir, 0.02f, 0);
    CHECK(!find_sent_destroy(10, NULL),
          "respawning static powerup does not broadcast DSS_DESTROYTHING");
}

// Scenario 3: Late/duplicate DSS_SYNCTHING (e.g. kyle.cog 0.25s SetCollideType
// or CreateBackpack UpdateState) must NOT clear SITH_TF_DESTROYED.
static void test_late_syncthing_does_not_resurrect_destroyed_item(void)
{
    reset_world();
    sithNet_isServer = 0;
    SithThing *gun = alloc_thing_slot(&g_curTemplates[2], &g_sectors[0], &(rdVector3){2, 3, 4});
    gun->guid = 0x00020005;
    gun->collide = SITH_COLLIDE_SPHERE;
    gun->flags = SITH_TF_CAPTURED | SITH_TF_INVULN;

    // Build a legitimate creator DSS_SYNCTHING packet (flags = SITH_TF_CAPTURED, alive)
    SithThing senderCopy = *gun;
    senderCopy.flags = SITH_TF_CAPTURED;
    sithDSSThing_UpdateState(&senderCopy, -1, 255);
    CHECK(g_sentCount == 1 && g_sent[0].msg.netMsg.cogMsgId == DSS_SYNCTHING,
          "built alive DSS_SYNCTHING");
    SithMessage lateSync = g_sent[0].msg;
    lateSync.netMsg.idx = 2;

    // Now the item is taken on this peer (marks SITH_TF_DESTROYED before next step)
    sithItem_SetItemTaken(gun, &g_things[1], 1);
    CHECK((gun->flags & SITH_TF_DESTROYED) != 0, "taken pulled gun marked SITH_TF_DESTROYED");

    // Late duplicate DSS_SYNCTHING arrives in the same message drain
    int res = sithDSSThing_ProcessStateUpdate(&lateSync);
    CHECK(res == 0, "ProcessStateUpdate rejects update for SITH_TF_DESTROYED thing");
    CHECK((gun->flags & SITH_TF_DESTROYED) != 0,
          "SITH_TF_DESTROYED remains set (item NOT resurrected)");
}

// Scenario 4: Out-of-order removal BEFORE DSS_CREATETHING (3-player triangle routing)
static void test_out_of_order_removal_before_create(void)
{
    reset_world();
    sithNet_isServer = 0;

    // Helper: craft DSS_CREATETHING for a backpack (marker) or pulled gun (pos)
    SithThing tmpBp = g_curTemplates[1];
    tmpBp.guid = 0x00020010;
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[1], &tmpBp, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage createBpMsg = g_sent[0].msg;
    createBpMsg.netMsg.idx = 2;

    SithThing tmpGun = g_curTemplates[2];
    tmpGun.guid = 0x00020011;
    rdVector3 pos = {1, 2, 3}, pyr = {0, 0, 0};
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[2], &tmpGun, NULL, &g_sectors[0], &pos, &pyr, 255, 1);
    SithMessage createGunMsg = g_sent[0].msg;
    createGunMsg.netMsg.idx = 2;

    SithThing tmpBp2 = g_curTemplates[1];
    tmpBp2.guid = 0x00020012;
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[1], &tmpBp2, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage createBp2Msg = g_sent[0].msg;
    createBp2Msg.netMsg.idx = 2;

    // 4a: DSS_TAKEITEM2 from Host arrives BEFORE DSS_CREATETHING for backpack 0x00020010
    SithMessage take2 = {0};
    take2.netMsg.idx = 1;
    take2.netMsg.cogMsgId = DSS_TAKEITEM2;
    take2.netMsg.msg_size = 8;
    take2.pktData[0] = 0x00020010;
    take2.pktData[1] = 0; // host player guid
    sithDSSThing_ProcessTake(&take2);

    g_createMarkerCalls = 0;
    sithDSSThing_ProcessCreateThing(&createBpMsg);
    CHECK(sithThing_GetGuidThing(0x00020010) == NULL && g_createMarkerCalls == 0,
          "out-of-order DSS_TAKEITEM2 prevents ghost backpack from spawning");

    sithDSSThing_ProcessCreateThing(&createBpMsg);
    CHECK(g_createMarkerCalls == 0, "a duplicate create still cannot resurrect the taken backpack");

    // 4b: DSS_DESTROYTHING from Host arrives BEFORE DSS_CREATETHING for pulled gun 0x00020011
    clear_sent();
    sithDSSThing_DestroyThing(0x00020011, -1);
    SithMessage destroyMsg = g_sent[0].msg;
    destroyMsg.netMsg.idx = 1;
    sithDSSThing_ProcessDestroyThing(&destroyMsg);

    g_createAtPosCalls = 0;
    sithDSSThing_ProcessCreateThing(&createGunMsg);
    CHECK(sithThing_GetGuidThing(0x00020011) == NULL && g_createAtPosCalls == 0,
          "out-of-order DSS_DESTROYTHING prevents ghost pulled gun from spawning");

    sithDSSThing_ProcessCreateThing(&createGunMsg);
    CHECK(g_createAtPosCalls == 0, "a duplicate create cannot resurrect the destroyed gun");

    // 4c: Unpatched host sends DSS_SYNCTHING(SITH_TF_DESTROYED) BEFORE DSS_CREATETHING for 0x00020012
    SithThing deadBp = g_curTemplates[1];
    deadBp.guid = 0x00020012;
    deadBp.sector = &g_sectors[0];
    deadBp.flags = SITH_TF_CAPTURED | SITH_TF_DESTROYED;
    clear_sent();
    sithDSSThing_UpdateState(&deadBp, -1, 255);
    SithMessage deadSync = g_sent[0].msg;
    deadSync.netMsg.idx = 1;
    sithDSSThing_ProcessStateUpdate(&deadSync);

    g_createMarkerCalls = 0;
    sithDSSThing_ProcessCreateThing(&createBp2Msg);
    CHECK(sithThing_GetGuidThing(0x00020012) == NULL && g_createMarkerCalls == 0,
          "out-of-order DSS_SYNCTHING(SITH_TF_DESTROYED) prevents ghost backpack from spawning");

    // 4d: Duplicate DSS_CREATETHING for an already-live dynamic GUID does not create a shadow copy
    SithThing liveBp = g_curTemplates[1];
    liveBp.guid = 0x00020013;
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[1], &liveBp, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage createLive = g_sent[0].msg;
    createLive.netMsg.idx = 2;
    g_createMarkerCalls = 0;
    CHECK(sithDSSThing_ProcessCreateThing(&createLive) == 1 && g_createMarkerCalls == 1,
          "normal DSS_CREATETHING spawns live backpack");
    CHECK(sithDSSThing_ProcessCreateThing(&createLive) == 0 && g_createMarkerCalls == 1,
          "duplicate DSS_CREATETHING does not spawn shadow copy");

    // 4e: Confirmed takes disable respawning items, and
    // slot forget clears tombstones when player leaves slot 1 (prefix 0x00020000).
    SithThing tmpResp = g_curTemplates[3];
    tmpResp.guid = 0x00020014;
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[3], &tmpResp, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage createResp = g_sent[0].msg;
    createResp.netMsg.idx = 2;
    take2.pktData[0] = 0x00020014;
    sithDSSThing_ProcessTake(&take2);
    CHECK(sithDSSThing_ProcessCreateThing(&createResp) == 1 && sithThing_GetGuidThing(0x00020014) != NULL,
          "TAKEITEM2 tombstone does not suppress a respawning item");
    CHECK(sithThing_GetGuidThing(0x00020014) && (sithThing_GetGuidThing(0x00020014)->flags & SITH_TF_DISABLED),
          "the host-confirmed take disables the created item for its respawn interval");

#ifdef HAS_REMOVED_GUID_TOMBSTONES
    clear_sent();
    sithDSSThing_DestroyThing(0x00020015, -1);
    destroyMsg = g_sent[0].msg;
    destroyMsg.netMsg.idx = 1;
    sithDSSThing_ProcessDestroyThing(&destroyMsg);
    sithDSSThing_ForgetRemovedGuidsForSlot(1); // prefix (1+1)<<16 = 0x00020000
    SithThing reusedGuid = g_curTemplates[1];
    reusedGuid.guid = 0x00020015;
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[1], &reusedGuid, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage createReused = g_sent[0].msg;
    createReused.netMsg.idx = 2;
    CHECK(sithDSSThing_ProcessCreateThing(&createReused) == 1 && sithThing_GetGuidThing(0x00020015) != NULL,
          "ForgetRemovedGuidsForSlot clears old player tombstones for rejoined slot");
#endif
}

// Scenario 5: sithItem_DestroyItem host and client expiry fixes
static void test_item_destroy_expiry(void)
{
    // 5a: Host destroys expired backpack with a single DSS_DESTROYTHING (no trailing DSS_THINGPOS)
    reset_world();
    sithNet_isServer = 1;
    SithThing *bp = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){1, 1, 1});
    bp->guid = 0x00020020;
    bp->renderFrame = 0; // host not looking at it
    sithItem_DestroyItem(bp);
    CHECK((bp->flags & SITH_TF_DESTROYED) != 0, "host expired backpack marked SITH_TF_DESTROYED");
    CHECK(g_sentCount == 1 && g_sent[0].msg.netMsg.cogMsgId == DSS_DESTROYTHING &&
          g_sent[0].msg.pktData[0] == 0x00020020 && g_sent[0].toId == -1,
          "host sends single DSS_DESTROYTHING(-1) on expired backpack without trailing DSS_THINGPOS");

    // 5b: Host staring at unpickupable collide==0 pulled gun destroys it instead of extending forever,
    // while Host staring at pickupable collide==1 backpack still extends msecLifeLeft=3000.
    reset_world();
    sithNet_isServer = 1;
    jkPlayer_currentTickIdx = 500;
    SithThing *unpickableGun = alloc_thing_slot(&g_curTemplates[2], &g_sectors[0], &(rdVector3){1, 1, 1});
    unpickableGun->guid = 0x00020021;
    unpickableGun->collide = SITH_COLLIDE_NONE;
    unpickableGun->renderFrame = 499; // renderFrame + 1 == jkPlayer_currentTickIdx
    sithItem_DestroyItem(unpickableGun);
    CHECK((unpickableGun->flags & SITH_TF_DESTROYED) != 0,
          "host destroys unpickupable collide==0 pulled gun even while looking at it");

    clear_sent();
    SithThing *visibleBp = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){1, 1, 1});
    visibleBp->guid = 0x00020022;
    visibleBp->collide = SITH_COLLIDE_SPHERE;
    visibleBp->renderFrame = 499;
    sithItem_DestroyItem(visibleBp);
    CHECK((visibleBp->flags & SITH_TF_DESTROYED) == 0 && visibleBp->msecLifeLeft == 3000,
          "host still extends pickupable visible backpack by 3000ms");

    // Single player keeps the original rule (JK.EXE 1.01 @ 0x4FC26A): any item in
    // view is extended, even one that cannot be picked up.
    reset_world();
    sithNet_isMulti = 0;
    sithNet_isServer = 0;
    sithMessage_g_outputstream = 0;
    jkPlayer_currentTickIdx = 500;
    SithThing *spItem = alloc_thing_slot(&g_curTemplates[2], &g_sectors[0], &(rdVector3){1, 1, 1});
    spItem->guid = 0x00010023;
    spItem->collide = SITH_COLLIDE_NONE;
    spItem->renderFrame = 499;
    sithItem_DestroyItem(spItem);
    CHECK((spItem->flags & SITH_TF_DESTROYED) == 0 && spItem->msecLifeLeft == 3000,
          "single player still extends a visible collide==0 item by 3000ms");

    // 5c: Client orphan-expiry fallback for dynamic non-respawning items,
    // reset on host extension, and disabled for static respawning powerups.
    reset_world();
    sithNet_isServer = 0;
    SithThing *orphanBp = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){1, 1, 1});
    orphanBp->guid = 0x00020023;
    orphanBp->msecLifeLeft = 0;
    sithItem_DestroyItem(orphanBp);
    CHECK((orphanBp->flags & SITH_TF_DESTROYED) == 0 && orphanBp->msecLifeLeft == 5000,
          "client gives host 5000ms grace before destroying orphaned dynamic item");

    // If host extends it via DSS_SYNCTHING(msecLifeLeft=3000), grace resets!
    SithThing ext = *orphanBp;
    ext.msecLifeLeft = 3000;
    clear_sent();
    sithDSSThing_UpdateState(&ext, -1, 255);
    SithMessage extMsg = g_sent[0].msg;
    extMsg.netMsg.idx = 1;
    CHECK(sithDSSThing_ProcessStateUpdate(&extMsg) == 1, "client accepts host extension");
    CHECK(orphanBp->msecLifeLeft == 3000, "client gets fresh 3000ms from host");

    // Next expiry starts a fresh grace window, and silence after grace destroys the orphan
    sithItem_DestroyItem(orphanBp);
    CHECK((orphanBp->flags & SITH_TF_DESTROYED) == 0 && orphanBp->msecLifeLeft == 5000,
          "grace window was reset by host extension");
    sithItem_DestroyItem(orphanBp);
    CHECK((orphanBp->flags & SITH_TF_DESTROYED) != 0,
          "client locally destroys orphaned dynamic backpack after silent grace window");

    // Static respawning powerup on client still waits forever for host
    SithThing *respPow = alloc_thing_slot(&g_curTemplates[3], &g_sectors[0], &(rdVector3){1, 1, 1});
    respPow->guid = 12;
    respPow->flags |= SITH_TF_DISABLED;
    sithItem_DestroyItem(respPow);
    sithItem_DestroyItem(respPow);
    CHECK((respPow->flags & SITH_TF_DESTROYED) == 0 && respPow->msecLifeLeft == 0,
          "client never locally destroys static respawning powerup");
}

// Scenario 6: sithDSSThing_ProcessTake & sithDSSThing_Take stale cleanup
static void test_process_take_and_host_take_cleanup(void)
{
    // Two peers see a dynamic item before its create reaches the host.
    reset_world();
    sithNet_isServer = 1;
    SithMessage take1 = {0};
    take1.netMsg.idx = 2;
    take1.netMsg.cogMsgId = DSS_TAKEITEM1;
    take1.netMsg.msg_size = 8;
    take1.pktData[0] = 0x00020030;
    take1.pktData[1] = 1;
    int toId = 0;
    sithDSSThing_ProcessTake(&take1);
    CHECK(g_sentCount == 0, "a missing dynamic item is not evidence of a permanent destruction");

    SithThing lateItem = g_curTemplates[3];
    lateItem.guid = 0x00020030;
    sithDSSThing_CreateThing(&g_curTemplates[3], &lateItem, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage lateCreate = g_sent[0].msg;
    clear_sent();
    g_createMarkerCalls = 0;
    sithDSSThing_ProcessCreateThing(&lateCreate);
    SithThing *taken = sithThing_GetGuidThing(0x00020030);
    CHECK(taken && (taken->flags & SITH_TF_DISABLED) && !(taken->flags & SITH_TF_DESTROYED),
          "host applies a reordered take to a respawning item through normal item handling");
    CHECK(g_sentCount == 1 && g_sent[0].msg.netMsg.cogMsgId == DSS_TAKEITEM2 &&
          g_sent[0].msg.pktData[1] == 1 && g_sent[0].toId == -1,
          "host confirms the take to all peers once it knows the item");
    sithDSSThing_ProcessCreateThing(&lateCreate);
    CHECK(g_createMarkerCalls == 1 && g_sentCount == 1, "duplicate create does not replay a deferred take");

    for (int scenario = 0; scenario < 4; ++scenario)
    {
        reset_world();
        sithNet_isServer = 1;
        take1.pktData[1] = scenario == 0 ? 2 : 1;
        sithDSSThing_ProcessTake(&take1);
        if (scenario == 1)
            g_packetClock += 5001;
        if (scenario == 2)
            sithDSSThing_ForgetRemovedGuidsForSlot(1);
        if (scenario == 3)
            sithDSSThing_ResetRemovedGuids();
        sithDSSThing_ProcessCreateThing(&lateCreate);
        taken = sithThing_GetGuidThing(0x00020030);
        CHECK(taken && !(taken->flags & (SITH_TF_DESTROYED | SITH_TF_DISABLED)) && g_sentCount == 0,
              "mismatched actor, expired request, player leave or world reset cannot consume a later item");
    }

    // 6b: Item already SITH_TF_DESTROYED on host (same frame) -> broadcasts DSS_DESTROYTHING(-1)
    reset_world();
    sithNet_isServer = 1;
    SithThing *dyingBp = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){1, 1, 1});
    dyingBp->guid = 0x00020031;
    dyingBp->flags |= SITH_TF_DESTROYED;
    take1.netMsg.idx = 2;
    take1.netMsg.cogMsgId = DSS_TAKEITEM1;
    take1.pktData[0] = 0x00020031;
    take1.pktData[1] = 1;
    sithDSSThing_ProcessTake(&take1);
    toId = 0;
    CHECK(find_sent_destroy(0x00020031, &toId) && toId == -1,
          "host broadcasts DSS_DESTROYTHING(-1) when TAKEITEM1 hits SITH_TF_DESTROYED dynamic item");

    // 6c: Item SITH_TF_DISABLED on host -> syncs disabled state back to requesting client
    reset_world();
    sithNet_isServer = 1;
    SithThing *disBp = alloc_thing_slot(&g_curTemplates[1], &g_sectors[0], &(rdVector3){1, 1, 1});
    disBp->guid = 0x00020032;
    disBp->flags |= SITH_TF_DISABLED;
    take1.netMsg.idx = 3;
    take1.netMsg.cogMsgId = DSS_TAKEITEM1;
    take1.pktData[0] = 0x00020032;
    take1.pktData[1] = 2;
    sithDSSThing_ProcessTake(&take1);
    toId = 0;
    CHECK(find_sent_sync(0x00020032, &toId) && toId == 3,
          "host syncs state back to requester when TAKEITEM1 hits SITH_TF_DISABLED item");

    // 6d: Host-side sithDSSThing_Take when !pItemThing2 for a dynamic item
    reset_world();
    sithNet_isServer = 1;
    SithThing unindexedBp = g_curTemplates[1];
    unindexedBp.guid = 0x00020033;
    sithComm_netMsgTmp.netMsg.idx = 99; // stale sender id from previous msg
    sithDSSThing_Take(&unindexedBp, &g_things[0], 255);
    toId = 0;
    CHECK(find_sent_destroy(0x00020033, &toId) && toId == -1,
          "host sithDSSThing_Take broadcasts DSS_DESTROYTHING(-1) instead of stale idx");
    CHECK((unindexedBp.flags & SITH_TF_DESTROYED) != 0,
          "host sithDSSThing_Take destroys unindexed dynamic item locally");

    clear_sent();
    SithThing unindexedRespawn = g_curTemplates[3];
    unindexedRespawn.guid = 0x00020034;
    sithDSSThing_Take(&unindexedRespawn, &g_things[0], 255);
    CHECK((unindexedRespawn.flags & SITH_TF_DISABLED) && !(unindexedRespawn.flags & SITH_TF_DESTROYED)
          && g_sentCount == 1 && g_sent[0].msg.netMsg.cogMsgId == DSS_TAKEITEM2,
          "an unindexed local respawning pickup gets a take confirmation instead of a permanent destroy");
}

// Scenario 8: MotS host take + racing client, sentinel negative GUID rejection,
// ProcessMOTSNew1, tombstone ring wrap/upgrade, and same-slot/same-netId ShowPlayer reset.
static void test_review_edge_cases(void)
{
    // 8a: MotS host takes a respawning item synchronously; host must NOT set
    // client-optimistic collide=0 | SITH_TF_10, so racing client gets clean UpdateState.
    reset_world();
    Main_bMotsCompat = 1;
    sithNet_isServer = 1;
    SithThing *respItem = alloc_thing_slot(&g_curTemplates[3], &g_sectors[0], &(rdVector3){1, 2, 3});
    respItem->guid = 12;
    respItem->collide = SITH_COLLIDE_SPHERE;
    respItem->flags = SITH_TF_CAPTURED;
    sithItem_SetItemTaken(respItem, &g_things[0], 0);
    CHECK(respItem->collide == SITH_COLLIDE_SPHERE && !(respItem->flags & SITH_TF_10),
          "MotS host take preserves collide=SPHERE and clears SITH_TF_10");
    CHECK((respItem->flags & SITH_TF_DISABLED) != 0,
          "MotS host take marks respawning item SITH_TF_DISABLED");

    clear_sent();
    SithMessage raceTake = {0};
    raceTake.netMsg.idx = 2;
    raceTake.netMsg.cogMsgId = DSS_TAKEITEM1;
    raceTake.netMsg.msg_size = 8;
    raceTake.pktData[0] = 12;
    raceTake.pktData[1] = 1;
    sithDSSThing_ProcessTake(&raceTake);
    int toId = 0;
    CHECK(find_sent_sync(12, &toId) && toId == 2,
          "MotS racing TAKEITEM1 on disabled item sends UpdateState to requester");
    if (g_sentCount > 0)
    {
        SithMessage *syncMsg = &g_sent[0].msg;
        NETMSG_IN_START(syncMsg);
        (void)NETMSG_POPS32(); // guid
        (void)NETMSG_POPS32(); // jkFlags
        (void)NETMSG_POPS32(); // msecLifeLeft
        (void)NETMSG_POPS16(); // sector
        int16_t syncedCollide = NETMSG_POPS16();
        (void)NETMSG_POPVEC3(); // pos
        uint32_t syncedFlags = NETMSG_POPU32();
        CHECK(syncedCollide == SITH_COLLIDE_SPHERE && !(syncedFlags & SITH_TF_10),
              "MotS disabled UpdateState does not push collide=NONE or SITH_TF_10");
    }

    // 8b: Negative / invalid sentinel GUIDs (-1, 0x80000001) are never treated as dynamic.
    reset_world();
    sithNet_isServer = 1;
    SithThing freedItem = g_curTemplates[1];
    freedItem.guid = -1;
    freedItem.flags = 0;
    sithComm_netMsgTmp.netMsg.idx = 7;
    sithDSSThing_Take(&freedItem, &g_things[0], 255);
    toId = 0;
    CHECK(!(freedItem.flags & SITH_TF_DESTROYED),
          "host sithDSSThing_Take does not mutate freed item with guid == -1");
    CHECK(find_sent_destroy(-1, &toId) && toId == 7,
          "host sithDSSThing_Take does not broadcast -1 as a dynamic GUID");

    // 8c: ProcessMOTSNew1 respects tombstones and drops duplicates.
    reset_world();
    Main_bMotsCompat = 1;
    sithNet_isServer = 0;
    sithDSSThing_DestroyThing(0x00020060, -1);
    SithMessage dMsg = g_sent[0].msg;
    dMsg.netMsg.idx = 1;
    sithDSSThing_ProcessDestroyThing(&dMsg);

    {
        NETMSG_START;
        NETMSG_PUSHS16(1);               // +backpack template
        NETMSG_PUSHS32(1);               // marker guid (g_things[1])
        NETMSG_PUSHS32(0x00020060);      // tombstoned newGuid
        NETMSG_END(DSS_MOTS_NEW_1);
    }
    SithMessage motsDead = sithComm_netMsgTmp;
    motsDead.netMsg.idx = 2;
    g_createMarkerCalls = 0;
    sithDSSThing_ProcessMOTSNew1(&motsDead);
    CHECK(sithThing_GetGuidThing(0x00020060) == NULL && g_createMarkerCalls == 0,
          "ProcessMOTSNew1 drops tombstoned dynamic GUID");

    {
        NETMSG_START;
        NETMSG_PUSHS16(1);               // +backpack template
        NETMSG_PUSHS32(1);               // marker guid
        NETMSG_PUSHS32(0x00020061);      // live newGuid
        NETMSG_END(DSS_MOTS_NEW_1);
    }
    SithMessage motsLive = sithComm_netMsgTmp;
    motsLive.netMsg.idx = 2;
    g_createMarkerCalls = 0;
    CHECK(sithDSSThing_ProcessMOTSNew1(&motsLive) == 1 && sithThing_GetGuidThing(0x00020061) != NULL,
          "ProcessMOTSNew1 creates a live dynamic pickup");
    g_createMarkerCalls = 0;
    CHECK(sithDSSThing_ProcessMOTSNew1(&motsLive) == 0 && g_createMarkerCalls == 0,
          "ProcessMOTSNew1 drops duplicate live dynamic GUID");

    // 8d: Ring wraparound (64 entries), takenOnly->hard-destroy upgrade, sentinel non-eviction,
    // and ShowPlayer clearing stale tombstones on same-slot + same-playerNetId reuse.
#ifdef HAS_REMOVED_GUID_TOMBSTONES
    reset_world();
    sithNet_isServer = 0;

    // takenOnly (DSS_TAKEITEM2) upgraded by DSS_DESTROYTHING blocks even respawning template 3
    SithMessage t2 = {0};
    t2.netMsg.idx = 1;
    t2.netMsg.cogMsgId = DSS_TAKEITEM2;
    t2.netMsg.msg_size = 8;
    t2.pktData[0] = 0x00020070;
    t2.pktData[1] = 0;
    sithDSSThing_ProcessTake(&t2);
    clear_sent();
    sithDSSThing_DestroyThing(0x00020070, -1);
    SithMessage hardD = g_sent[0].msg;
    hardD.netMsg.idx = 1;
    sithDSSThing_ProcessDestroyThing(&hardD);

    SithThing respDyn = g_curTemplates[3];
    respDyn.guid = 0x00020070;
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[3], &respDyn, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage respCreate = g_sent[0].msg;
    respCreate.netMsg.idx = 2;
    g_createMarkerCalls = 0;
    sithDSSThing_ProcessCreateThing(&respCreate);
    CHECK(sithThing_GetGuidThing(0x00020070) == NULL && g_createMarkerCalls == 0,
          "hard DSS_DESTROYTHING upgrades takenOnly tombstone for dynamic GUID");

    // Sentinel -1 destroys must NOT evict real tombstones in the 64-entry ring
    reset_world();
    sithNet_isServer = 0;
    clear_sent();
    sithDSSThing_DestroyThing(0x00020080, -1);
    SithMessage keepD = g_sent[0].msg;
    keepD.netMsg.idx = 1;
    sithDSSThing_ProcessDestroyThing(&keepD);
    for (int i = 0; i < 80; i++)
    {
        clear_sent();
        sithDSSThing_DestroyThing(-1 - i, -1);
        SithMessage badD = g_sent[0].msg;
        badD.netMsg.idx = 1;
        sithDSSThing_ProcessDestroyThing(&badD);
    }
    SithThing keepBp = g_curTemplates[1];
    keepBp.guid = 0x00020080;
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[1], &keepBp, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage keepCreate = g_sent[0].msg;
    keepCreate.netMsg.idx = 2;
    g_createMarkerCalls = 0;
    sithDSSThing_ProcessCreateThing(&keepCreate);
    CHECK(sithThing_GetGuidThing(0x00020080) == NULL && g_createMarkerCalls == 0,
          "invalid negative GUIDs do not evict real tombstones");

    // 64-entry wraparound evicts entry 0 after 64 newer valid tombstones
    reset_world();
    sithNet_isServer = 0;
    for (int i = 0; i < 65; i++)
    {
        clear_sent();
        sithDSSThing_DestroyThing(0x00020100 + i, -1);
        SithMessage wD = g_sent[0].msg;
        wD.netMsg.idx = 1;
        sithDSSThing_ProcessDestroyThing(&wD);
    }
    SithThing oldestBp = g_curTemplates[1];
    oldestBp.guid = 0x00020100;
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[1], &oldestBp, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage oldestCreate = g_sent[0].msg;
    oldestCreate.netMsg.idx = 2;
    CHECK(sithDSSThing_ProcessCreateThing(&oldestCreate) == 1 && sithThing_GetGuidThing(0x00020100) != NULL,
          "64-entry tombstone ring wraps and evicts oldest entry");

    // Same-slot + same-playerNetId ShowPlayer clears stale tombstones for that slot
    reset_world();
    sithNet_isServer = 0;
    jkPlayer_playerInfos[1].pLocalPlayer = &g_things[1];
    jkPlayer_playerInfos[1].flags = 5;
    jkPlayer_playerInfos[1].playerNetId = 2;
    clear_sent();
    sithDSSThing_DestroyThing(0x00020001, -1);
    SithMessage staleD = g_sent[0].msg;
    staleD.netMsg.idx = 1;
    sithDSSThing_ProcessDestroyThing(&staleD);
    sithPlayer_ShowPlayer(1, 2); // new occupant in slot 1 reusing playerNetId 2
    SithThing freshBp = g_curTemplates[1];
    freshBp.guid = 0x00020001;
    clear_sent();
    sithDSSThing_CreateThing(&g_curTemplates[1], &freshBp, &g_things[1], NULL, NULL, NULL, 255, 1);
    SithMessage freshCreate = g_sent[0].msg;
    freshCreate.netMsg.idx = 2;
    CHECK(sithDSSThing_ProcessCreateThing(&freshCreate) == 1 && sithThing_GetGuidThing(0x00020001) != NULL,
          "sithPlayer_ShowPlayer clears stale tombstones when slot and playerNetId are reused");
#endif
}

int main(void)
{
    test_pulled_gun_multistep_out_of_sector();
    test_host_out_of_sector_backpack_and_guards();
    test_late_syncthing_does_not_resurrect_destroyed_item();
    test_out_of_order_removal_before_create();
    test_item_destroy_expiry();
    test_process_take_and_host_take_cleanup();
    test_review_edge_cases();

    if (g_failures)
    {
        fprintf(stderr, "FAIL: %d/%d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("PASS: %d checks, 0 failed\n", g_checks);
    return 0;
}
