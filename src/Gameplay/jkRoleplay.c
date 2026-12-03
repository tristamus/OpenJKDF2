#include "Gameplay/jkRoleplay.h"

#include "stdPlatform.h"
#include "globals.h"
#include "jk.h"

#include "Cog/sithCog.h"
#include "Cog/sithCogExec.h"
#include "Devices/sithConsole.h"
#include "Devices/sithControl.h"
#include "Dss/sithDSSThing.h"
#include "Dss/sithMulti.h"
#include "Engine/rdKeyframe.h"
#include "Engine/rdPuppet.h"
#include "Engine/sithCamera.h"
#include "Engine/sithCollision.h"
#include "Engine/sithKeyFrame.h"
#include "Engine/sithPhysics.h"
#include "Engine/sithPuppet.h"
#include "Gameplay/jkSaber.h"
#include "Gameplay/sithInventory.h"
#include "Gameplay/sithPlayer.h"
#include "Gameplay/sithPlayerActions.h"
#include "Gameplay/sithTime.h"
#include "General/stdConffile.h"
#include "General/stdFont.h"
#include "General/stdHashtbl.h"
#include "General/stdMath.h"
#include "General/stdString.h"
#include "Main/Main.h"
#include "Main/jkDev.h"
#include "Main/jkHud.h"
#include "Main/sithCommand.h"
#include "Main/sithCvar.h"
#include "Primitives/rdMatrix.h"
#include "Primitives/rdModel3.h"
#include "Primitives/rdVector.h"
#include "World/jkPlayer.h"
#include "World/sithActor.h"
#include "World/sithModel.h"
#include "World/sithSector.h"
#include "World/sithSurface.h"
#include "World/sithTemplate.h"
#include "World/sithThing.h"
#include "World/sithWeapon.h"
#include "World/sithWorld.h"

#ifdef PLATFORM_WSRELAY
#include "Gameplay/sithDuelCombat.h"
#include "Platform/Networking/WSRelay/stdComm_WSRelay.h"
#endif

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* =========================================================================
 * Internal State
 * ========================================================================= */

#define JKRP_MAX_STANDALONE_KEYS 24
#define JKRP_MAX_SPAWNED_PROPS   32
#define JKRP_MAX_SKINS           128

typedef struct jkRpStandaloneKey {
    int loaded;
    char name[32];
    rdKeyframe keyframe;
} jkRpStandaloneKey;

typedef struct jkRpSectorLightSnap {
    flex_t ambientLight;
    flex_t extraLight;
    rdVector3 tint;
} jkRpSectorLightSnap;

typedef struct jkRpSpawnedPropRef {
    int inUse;
    int thingIdx;
    uint32_t signature;
    char name[32];
} jkRpSpawnedPropRef;

/* Host > Advanced "Roleplay animations & actions" (jkGUINetHost.c), saved as
 * bRoleplay; what a game this browser hosts puts in its multiModeFlags. */
int jkRoleplay_bHostRoleplay = 0;

/* Whether roleplay runs here now (see jkRoleplay.h). It replaces PR #169's
 * per-player rp_enabled cvar, which was on for everyone by default. */
int jkRoleplay_IsOn(void)
{
    return sithNet_isMulti && (sithMulti_multiModeFlags & JKRP_MULTIMODEFLAG_ROLEPLAY) != 0;
}

/* Persisted CVAR backing variables (CVARTYPE_STR requires char[SITHCVAR_MAX_STRLEN]!) */
static int s_cvarAutoThirdPerson = 1;
static int s_cvarHudPrompts = 1;
static int s_cvarCredits = 100;
static char s_cvarRpName[SITHCVAR_MAX_STRLEN] = "Kyle";
static char s_cvarRpTitle[SITHCVAR_MAX_STRLEN] = "";

/* Active RP local player state */
static struct {
    int pose;                      /* jkRpPoseId */
    int activeEmoteId;             /* jkRpEmoteId (upper-body or full-body) */
    int poseTrack;                 /* puppet track index for full-body pose, -1 if none */
    int poseTrackGuid;             /* DSS track GUID */
    int emoteTrack;                /* puppet track index for layered emote, -1 if none */
    int emoteTrackGuid;            /* DSS track GUID */
    uint32_t poseStartMs;
    int seatedArmed;               /* 1 when playing lower-body-only rp_sit_armed.key */

    /* Target furniture / ledge info */
    int hasTargetThing;
    int targetThingIdx;
    uint32_t targetThingSig;
    jkRpFurnitureClass targetFurnClass;
    char targetModel[64];
    int targetWasCapturedToilet;

    /* Saved state for clean StandUp restoration */
    int hasSavedState;
    rdVector3 exitPos;
    rdMatrix34 exitOrient;
    SithSector* exitSector;
    uint32_t savedPhysicsFlags;
    uint32_t savedCollide;
    rdVector3 savedEyeOffset;
    int savedCamIdx;
    int switchedCamOnPose;

    /* Locked pose target transform (re-enforced each tick against drift) */
    int lockTransform;
    rdVector3 lockedPos;
    rdMatrix34 lockedOrient;

    /* Stance toggles */
    int walkMode;
    int holstered;
    uint32_t savedRenderWeaponFlag;
    int peaceMode;

    /* Orbit / Photo Camera */
    int orbitCam;
    flex_t orbitYaw;
    flex_t orbitPitch;
    flex_t orbitDist;
    int orbitSavedCamIdx;
    int photoMode;
    int photoSavedNoHud;

    /* Economy (per-player wallets so remote MP peers never drain host credits) */
    jkRpCreditAccount credits;
    jkRpCreditAccount playerCredits[JKPLAYER_NUM_INFOS];
    int playerCreditsInitted;

    /* Time of Day snapshot */
    int timeActive;
    float timeHour;
    int saveRestoredTime;
    float savePrevTimeHour;
    SithWorld* timeWorld;
    int numSectorSnaps;
    jkRpSectorLightSnap* sectorSnaps;
    int numSurfaceSnaps;
    flex_t* surfaceExtraSnaps;

    /* Door Locks & Spawned Props */
    jkRpDoorLockTable doorLocks;
    jkRpSpawnedPropRef spawnedProps[JKRP_MAX_SPAWNED_PROPS];
    int numSpawnedProps;

    /* Skins cache (from misc\models.dat) */
    int skinsLoaded;
    int numSkins;
    int curSkinIdx;
    char skinModels[JKRP_MAX_SKINS][32];

    /* HUD Prompt & Notice telemetry */
    uint32_t lastProbeMs;
    char promptText[128];
    char lastNotice[256];
} s_rp;

static jkRpStandaloneKey s_standaloneKeys[JKRP_MAX_STANDALONE_KEYS];

/* =========================================================================
 * Utility Helpers
 * ========================================================================= */

static SithThing* rp_get_local_player(void)
{
#ifdef PLATFORM_WSRELAY
    if (stdComm_WSRelay_bViewer)
        return NULL;
#endif
    if (!sith_bOpen || !sithWorld_bLoaded || !sithWorld_g_pCurrentWorld)
        return NULL;
    SithThing* p = sithPlayer_g_pLocalPlayerThing;
    if (!p || p->type != SITH_THING_PLAYER)
        return NULL;
    return p;
}

static int rp_is_in_duel(const SithThing* pPlayer)
{
#ifdef PLATFORM_WSRELAY
    if (pPlayer && sithDuelCombat_Phase(pPlayer) != 0)
        return 1;
#else
    (void)pPlayer;
#endif
    return 0;
}

static SithThing* rp_validate_thing_ref(int idx, uint32_t sig)
{
    if (!sithWorld_g_pCurrentWorld || !sithWorld_g_pCurrentWorld->aThings)
        return NULL;
    if (idx < 0 || idx >= sithWorld_g_pCurrentWorld->numThingsLoaded)
        return NULL;
    SithThing* t = &sithWorld_g_pCurrentWorld->aThings[idx];
    if (t->type == SITH_THING_FREE || t->signature != sig)
        return NULL;
    return t;
}

static const char* rp_get_model_name(const SithThing* pThing)
{
    if (!pThing) return "";
    if (pThing->renderData.type == RD_THING_MODEL3 && pThing->renderData.model3)
        return pThing->renderData.model3->filename;
    return "";
}

static const char* rp_get_template_name(const SithThing* pThing)
{
    if (!pThing) return "";
#ifdef SITH_DEBUG_STRUCT_NAMES
    if (pThing->aName[0]) return pThing->aName;
    if (pThing->pTemplate && pThing->pTemplate->aName[0]) return pThing->pTemplate->aName;
#endif
    return "";
}

static int rp_is_player_alive(const SithThing* pThing)
{
    if (!pThing) return 0;
    if (pThing->flags & SITH_TF_DEAD) return 0;
    if ((pThing->type == SITH_THING_PLAYER || pThing->type == SITH_THING_ACTOR) &&
        pThing->actorParams.health <= 0.0f) {
        return 0;
    }
    return 1;
}

static void rp_get_display_name(char* outBuf, size_t outSize)
{
    const char* name = s_cvarRpName[0] ? s_cvarRpName : "Kyle";
    /* Added: in a multiplayer game, a player who hasn't set /rpname goes by
     * their own player name, so not everyone shows up as "Kyle". */
    char mpName[64];
    if (sithNet_isMulti && !strcmp(name, "Kyle") && sithPlayer_g_pLocalPlayer &&
        sithPlayer_g_pLocalPlayer->player_name[0]) {
        stdString_WcharToChar(mpName, sithPlayer_g_pLocalPlayer->player_name, (int)sizeof(mpName) - 1);
        mpName[sizeof(mpName) - 1] = 0;
        if (mpName[0]) name = mpName;
    }
    const char* title = s_cvarRpTitle[0] ? s_cvarRpTitle : "";
    if (title[0]) {
        snprintf(outBuf, outSize, "[%.31s] %.48s", title, name);
    } else {
        snprintf(outBuf, outSize, "%.63s", name);
    }
}

static void rp_notify(const char* msg, int broadcastMulti)
{
    if (!msg || !*msg) return;
    snprintf(s_rp.lastNotice, sizeof(s_rp.lastNotice), "%.255s", msg);

#ifdef ARCH_WASM
    if (broadcastMulti && sithNet_isMulti) {
        jkDev_logKind = 3;
        jkDev_pLogText = msg;
    }
#endif
    jkDev_DebugLog(msg);
#ifdef ARCH_WASM
    if (broadcastMulti && sithNet_isMulti) {
        jkDev_logKind = 0;
        jkDev_pLogText = NULL;
    }
#endif
    if (broadcastMulti && sithNet_isMulti) {
        /* arg1 = -1 prints raw formatted string on all clients (sithMulti_ProcessChat) */
        sithMulti_SendChat(msg, -1, -1);
    }
}

static void rp_notify_local(const char* msg)
{
    rp_notify(msg, 0);
}

static int rp_get_cur_cam_idx(void)
{
    if (!sithCamera_g_pCurCamera) return 0;
    ptrdiff_t idx = sithCamera_g_pCurCamera - sithCamera_g_aCameras;
    if (idx < 0 || idx >= 7) return 0;
    return (int)idx;
}

static jkRpFurnitureClass rp_classify_thing(const SithThing* pThing)
{
    if (!pThing) return JKRP_FURN_NONE;
    if (pThing->type == SITH_THING_PLAYER || pThing->type == SITH_THING_ACTOR ||
        pThing->type == SITH_THING_ITEM || pThing->type == SITH_THING_WEAPON ||
        pThing->type == SITH_THING_EXPLOSION || pThing->type == SITH_THING_PARTICLE ||
        pThing->type == SITH_THING_CORPSE || pThing->type == SITH_THING_FREE)
        return JKRP_FURN_NONE;

    int isPathMover = (pThing->moveType == SITH_MT_PATH) ? 1 : 0;
    int numFrames = 0;
    if (isPathMover) {
        int lf = pThing->trackParams.loadedFrames;
        int sf = pThing->trackParams.sizeFrames;
        numFrames = (lf > sf) ? lf : sf;
    }
    int isCaptured = (pThing->flags & SITH_TF_CAPTURED) ? 1 : 0;

    return jkRoleplay_ClassifyFurnitureName(
        rp_get_model_name(pThing),
        rp_get_template_name(pThing),
        isPathMover,
        numFrames,
        isCaptured
    );
}

static flex_t rp_player_floor_z(const SithThing* pPlayer)
{
    if (!pPlayer) return 0.0f;
    flex_t insertZ = 0.1201f;
    if (pPlayer->renderData.type == RD_THING_MODEL3 &&
        pPlayer->renderData.model3 &&
        pPlayer->renderData.model3->insertOffset.z > 0.02f) {
        insertZ = pPlayer->renderData.model3->insertOffset.z;
    }
    return pPlayer->position.z - insertZ;
}

/* =========================================================================
 * Dynamic Custom .KEY Loader (Static World 0x8000|idx + Standalone Fallback)
 * ========================================================================= */

static rdKeyframe* rp_load_keyframe_exact(const char* filename)
{
    if (!filename || !*filename) return NULL;

    /* 1. Already in global keyframe hashtable (static or current world)? */
    if (sithPuppet_pKeyHashtable) {
        rdKeyframe* existing = (rdKeyframe*)stdHashtbl_Find(sithPuppet_pKeyHashtable, filename);
        if (existing) return existing;
    }

    /* 2. Prefer loading into sithWorld_g_pStaticWorld so it gets 0x8000 | idx for MP DSS_PLAYKEY */
    if (sithWorld_g_pStaticWorld &&
        sithWorld_g_pStaticWorld->aKeyframes &&
        sithWorld_g_pStaticWorld->numKeyframes < sithWorld_g_pStaticWorld->sizeKeyframes) {
        SithWorld* prevLast = sithWorld_g_pLastLoadedWorld;
        sithWorld_g_pLastLoadedWorld = sithWorld_g_pStaticWorld;
        rdKeyframe* loaded = sithKeyFrame_LoadEntry(filename);
        sithWorld_g_pLastLoadedWorld = prevLast;
        if (loaded) return loaded;
    }

    /* 3. Standalone fallback (zero dependency on JKL sizeKeyframes) */
    for (int i = 0; i < JKRP_MAX_STANDALONE_KEYS; ++i) {
        if (s_standaloneKeys[i].loaded && !__strcmpi(s_standaloneKeys[i].name, filename)) {
            return &s_standaloneKeys[i].keyframe;
        }
    }
    for (int i = 0; i < JKRP_MAX_STANDALONE_KEYS; ++i) {
        if (!s_standaloneKeys[i].loaded) {
            char fpath[128];
            snprintf(fpath, sizeof(fpath), "3do\\key\\%s", filename);
            memset(&s_standaloneKeys[i].keyframe, 0, sizeof(rdKeyframe));
            if (rdKeyframe_LoadEntry(fpath, &s_standaloneKeys[i].keyframe)) {
                s_standaloneKeys[i].keyframe.id = (uint32_t)-1; /* standalone: do not send invalid DSS id */
                snprintf(s_standaloneKeys[i].name, sizeof(s_standaloneKeys[i].name), "%s", filename);
                s_standaloneKeys[i].loaded = 1;
                return &s_standaloneKeys[i].keyframe;
            }
            break;
        }
    }

    return NULL;
}

static rdKeyframe* rp_load_keyframe_with_stock_fallback(const jkRpEmoteSpec* spec)
{
    if (!spec) return NULL;
    rdKeyframe* kf = rp_load_keyframe_exact(spec->keyFilename);
    if (kf) return kf;

    /* Graceful fallback if rp_mod.gob / loose rp_*.key files aren't staged */
    const char* fallback = "kystand0.key";
    switch (spec->emoteId) {
        case JKRP_EMOTE_SIT:
        case JKRP_EMOTE_SITGROUND:
        case JKRP_EMOTE_KNEEL:
        case JKRP_EMOTE_MEDITATE:
            fallback = "kycrchgn.key";
            break;
        case JKRP_EMOTE_SLEEP:
            fallback = "kyftdeth.key";
            break;
        case JKRP_EMOTE_WAVE:
        case JKRP_EMOTE_SALUTE:
        case JKRP_EMOTE_DRINK:
        case JKRP_EMOTE_SMOKE:
        case JKRP_EMOTE_CHEER:
        case JKRP_EMOTE_CLAP:
            fallback = "kyusew0.key";
            break;
        case JKRP_EMOTE_BOW:
        case JKRP_EMOTE_LEAN:
        case JKRP_EMOTE_SURRENDER:
        case JKRP_EMOTE_DANCE:
        default:
            fallback = "kyusef0.key";
            break;
    }
    kf = rp_load_keyframe_exact(fallback);
    if (kf) return kf;
    return rp_load_keyframe_exact("kystand0.key");
}

static void rp_free_standalone_keys(void)
{
    for (int i = 0; i < JKRP_MAX_STANDALONE_KEYS; ++i) {
        if (s_standaloneKeys[i].loaded) {
            rdKeyframe_FreeEntry(&s_standaloneKeys[i].keyframe);
            memset(&s_standaloneKeys[i], 0, sizeof(s_standaloneKeys[i]));
        }
    }
}

/* =========================================================================
 * 4-Track Puppet Hygiene (RDPUPPET_MAX_TRACKS == 4)
 * ========================================================================= */

static void rp_stop_track(SithThing* pThing, int* pTrack, int* pGuid, flex_t fadeSecs)
{
    if (!pThing || !pThing->renderData.puppet || !pTrack) return;
    int tr = *pTrack;
    if (tr >= 0 && tr < RDPUPPET_MAX_TRACKS) {
        rdPuppet* pup = pThing->renderData.puppet;
        if (pup->aTracks[tr].status != 0) {
            if (fadeSecs <= 0.0f) {
                rdPuppet_RemoveTrack(pup, tr);
            } else {
                sithPuppet_StopKey(pup, tr, fadeSecs);
            }
            if (sithMessage_g_outputstream && pGuid && *pGuid != 0) {
                sithDSSThing_StopKey(pThing, *pGuid, fadeSecs, -1, 255);
            }
        }
    }
    *pTrack = -1;
    if (pGuid) *pGuid = 0;
}

static void rp_ensure_free_puppet_track(rdPuppet* pPuppet, int protectedTrack)
{
    if (!pPuppet) return;
    for (int i = 0; i < RDPUPPET_MAX_TRACKS; ++i) {
        if (pPuppet->aTracks[i].status == 0)
            return; /* already have a free slot */
    }
    /* Evict lowest-priority non-protected track so RP playback never fails */
    int victim = -1;
    int lowestPri = 999999;
    for (int i = 0; i < RDPUPPET_MAX_TRACKS; ++i) {
        if (i == protectedTrack) continue;
        int pri = pPuppet->aTracks[i].highPri;
        if (victim < 0 || pri < lowestPri) {
            victim = i;
            lowestPri = pri;
        }
    }
    if (victim >= 0) {
        rdPuppet_RemoveTrack(pPuppet, victim);
    }
}

static int rp_play_keyframe_on_thing(
    SithThing* pThing,
    rdKeyframe* pKey,
    int lowPri,
    int highPri,
    int flags,
    int protectedTrack,
    int* outGuid
)
{
    if (!pThing || !pThing->renderData.puppet || !pKey) return -1;
    rdPuppet* pup = pThing->renderData.puppet;

    /* Check if flags & 0x08 will reuse an existing track; otherwise ensure a free slot */
    int reuseExisting = 0;
    if (flags & 0x08) {
        for (int i = 0; i < RDPUPPET_MAX_TRACKS; ++i) {
            if (pup->aTracks[i].keyframe == pKey) {
                reuseExisting = 1;
                break;
            }
        }
    }
    if (!reuseExisting) {
        rp_ensure_free_puppet_track(pup, protectedTrack);
    }

    int track = sithPuppet_PlayKey(pup, pKey, lowPri, highPri, flags, NULL);
    if (track >= 0 && track < RDPUPPET_MAX_TRACKS) {
        int guid = pup->aTracks[track].field_130;
        if (outGuid) *outGuid = guid;
        /* Sync over MP DSS_PLAYKEY when keyframe has a valid static/world ID */
        if (sithMessage_g_outputstream && pKey->id != (uint32_t)-1) {
            sithDSSThing_PlayKey(pThing, pKey, flags, (int16_t)lowPri, guid, -1, 255);
        }
    }
    return track;
}

/* =========================================================================
 * rdModel3 -> Pure Geoset-0 Furniture Solver Adapter
 * ========================================================================= */

static int rp_analyze_rdmodel3(
    const rdModel3* pModel,
    jkRpFurnitureClass furnClass,
    int hasLocalApproach,
    float localApproachX,
    float localApproachY,
    jkRpFurnitureGeom* outGeom
)
{
    if (!pModel || !outGeom || pModel->numGeos == 0)
        return 0;

    const rdGeoset* geo = &pModel->aGeos[0];
    if (geo->numMeshes == 0 || !geo->aMeshes || geo->numMeshes > 256)
        return 0;

    jkRpMeshDesc* meshes = (jkRpMeshDesc*)calloc(geo->numMeshes, sizeof(jkRpMeshDesc));
    jkRpVec3** meshVerts = (jkRpVec3**)calloc(geo->numMeshes, sizeof(jkRpVec3*));
    jkRpFaceDesc** meshFaces = (jkRpFaceDesc**)calloc(geo->numMeshes, sizeof(jkRpFaceDesc*));
    jkRpNodeDesc* nodes = NULL;
    int numNodes = (int)pModel->numHNodes;

    if (!meshes || !meshVerts || !meshFaces) {
        free(meshes);
        free(meshVerts);
        free(meshFaces);
        return 0;
    }

    for (uint32_t m = 0; m < geo->numMeshes; ++m) {
        const rdMesh* src = &geo->aMeshes[m];
        if (src->numVertices > 0 && src->aVertices) {
            meshVerts[m] = (jkRpVec3*)malloc((size_t)src->numVertices * sizeof(jkRpVec3));
            if (meshVerts[m]) {
                for (int v = 0; v < src->numVertices; ++v) {
                    meshVerts[m][v].x = (float)src->aVertices[v].x;
                    meshVerts[m][v].y = (float)src->aVertices[v].y;
                    meshVerts[m][v].z = (float)src->aVertices[v].z;
                }
                meshes[m].numVertices = src->numVertices;
                meshes[m].vertices = meshVerts[m];
            }
        }
        if (src->numFaces > 0 && src->faces) {
            meshFaces[m] = (jkRpFaceDesc*)malloc((size_t)src->numFaces * sizeof(jkRpFaceDesc));
            if (meshFaces[m]) {
                for (int f = 0; f < src->numFaces; ++f) {
                    meshFaces[m][f].numVertices = (int)src->faces[f].numVertices;
                    meshFaces[m][f].vertexIndices = src->faces[f].vertexPosIdx;
                    meshFaces[m][f].hasNormal = 1;
                    meshFaces[m][f].normal.x = (float)src->faces[f].normal.x;
                    meshFaces[m][f].normal.y = (float)src->faces[f].normal.y;
                    meshFaces[m][f].normal.z = (float)src->faces[f].normal.z;
                }
                meshes[m].numFaces = src->numFaces;
                meshes[m].faces = meshFaces[m];
            }
        }
    }

    if (numNodes > 0 && pModel->aHierarchyNodes && numNodes <= 512) {
        nodes = (jkRpNodeDesc*)calloc((size_t)numNodes, sizeof(jkRpNodeDesc));
        if (nodes) {
            for (int n = 0; n < numNodes; ++n) {
                const rdHierarchyNode* hn = &pModel->aHierarchyNodes[n];
                nodes[n].meshIdx = (int)hn->meshIdx;
                nodes[n].parentIdx = (hn->parent && hn->parent >= pModel->aHierarchyNodes &&
                                      hn->parent < pModel->aHierarchyNodes + numNodes)
                                     ? (int)(hn->parent - pModel->aHierarchyNodes) : -1;
                nodes[n].pos.x = (float)hn->pos.x;
                nodes[n].pos.y = (float)hn->pos.y;
                nodes[n].pos.z = (float)hn->pos.z;
                nodes[n].rot.x = (float)hn->rot.x;
                nodes[n].rot.y = (float)hn->rot.y;
                nodes[n].rot.z = (float)hn->rot.z;
                nodes[n].pivot.x = (float)hn->pivot.x;
                nodes[n].pivot.y = (float)hn->pivot.y;
                nodes[n].pivot.z = (float)hn->pivot.z;
            }
        }
    }

    jkRpModelDesc desc;
    desc.numMeshes = (int)geo->numMeshes;
    desc.meshes = meshes;
    desc.numNodes = nodes ? numNodes : 0;
    desc.nodes = nodes;

    int ok = jkRoleplay_AnalyzeFurnitureModel(&desc, furnClass, hasLocalApproach, localApproachX, localApproachY, outGeom);

    for (uint32_t m = 0; m < geo->numMeshes; ++m) {
        free(meshVerts[m]);
        free(meshFaces[m]);
    }
    free(meshes);
    free(meshVerts);
    free(meshFaces);
    free(nodes);
    return ok;
}

/* =========================================================================
 * Pose Entry / Exit Helpers
 * ========================================================================= */

static void rp_save_standing_state(SithThing* pPlayer)
{
    if (!pPlayer || s_rp.hasSavedState) return;
    rdVector_Copy3(&s_rp.exitPos, &pPlayer->position);
    rdMatrix_Copy34(&s_rp.exitOrient, &pPlayer->orient);
    s_rp.exitSector = pPlayer->sector;
    s_rp.savedPhysicsFlags = pPlayer->physicsParams.flags;
    s_rp.savedCollide = pPlayer->collide;
    rdVector_Copy3(&s_rp.savedEyeOffset, &pPlayer->actorParams.eyeOffset);
    s_rp.savedCamIdx = rp_get_cur_cam_idx();
    s_rp.switchedCamOnPose = 0;
    s_rp.hasSavedState = 1;
}

static void rp_maybe_auto_thirdperson(SithThing* pPlayer)
{
    if (!pPlayer || pPlayer != rp_get_local_player()) return;
    if (s_cvarAutoThirdPerson && !s_rp.orbitCam && rp_get_cur_cam_idx() == 0) {
        sithCamera_SetCameraFocus(&sithCamera_g_aCameras[1], pPlayer, NULL);
        sithCamera_SetCurrentCamera(&sithCamera_g_aCameras[1]);
        s_rp.switchedCamOnPose = 1;
    }
}

static void rp_build_upright_orient(rdMatrix34* outMat, flex_t fx, flex_t fy)
{
    flex_t len = sqrtf(fx * fx + fy * fy);
    if (len < 1e-4f) {
        fx = 0.0f;
        fy = 1.0f;
    } else {
        fx /= len;
        fy /= len;
    }
    /* In Sith coords: lvec = forward, uvec = (0,0,1), rvec = lvec x uvec = (fy, -fx, 0) */
    outMat->lvec.x = fx;
    outMat->lvec.y = fy;
    outMat->lvec.z = 0.0f;
    outMat->uvec.x = 0.0f;
    outMat->uvec.y = 0.0f;
    outMat->uvec.z = 1.0f;
    outMat->rvec.x = fy;
    outMat->rvec.y = -fx;
    outMat->rvec.z = 0.0f;
    rdVector_Zero3(&outMat->scale);
}

static void rp_zero_sleep_spine(SithThing* pPlayer)
{
    if (!pPlayer || !pPlayer->pPuppetClass || pPlayer->renderData.type != RD_THING_MODEL3)
        return;
    rdVector3* h2 = pPlayer->renderData.hierarchyNodes2;
    if (!h2 || !pPlayer->renderData.model3) return;
    int maxNodes = (int)pPlayer->renderData.model3->numHNodes;
    int torsoIdx = pPlayer->pPuppetClass->aJoints[JOINTTYPE_TORSO];
    int neckIdx = pPlayer->pPuppetClass->aJoints[JOINTTYPE_NECK];
    if (torsoIdx >= 0 && torsoIdx < maxNodes) {
        h2[torsoIdx].x = 0.0f;
        h2[torsoIdx].y = 0.0f;
        h2[torsoIdx].z = 0.0f;
    }
    if (neckIdx >= 0 && neckIdx < maxNodes) {
        h2[neckIdx].x = stdMath_Clamp(h2[neckIdx].x, -12.0f, 12.0f);
        h2[neckIdx].y = 0.0f;
    }
}

static void rp_reset_head_yaw(SithThing* pPlayer)
{
    if (!pPlayer) return;
    if (pPlayer->type == SITH_THING_ACTOR || pPlayer->type == SITH_THING_PLAYER || pPlayer->type == SITH_THING_CORPSE) {
        pPlayer->actorParams.headPYR.y = 0.0f;
        if (pPlayer->pPuppetClass && pPlayer->renderData.type == RD_THING_MODEL3 &&
            pPlayer->renderData.model3 && pPlayer->renderData.hierarchyNodes2) {
            int maxNodes = (int)pPlayer->renderData.model3->numHNodes;
            int torsoIdx = pPlayer->pPuppetClass->aJoints[JOINTTYPE_TORSO];
            int neckIdx = pPlayer->pPuppetClass->aJoints[JOINTTYPE_NECK];
            if (torsoIdx >= 0 && torsoIdx < maxNodes)
                pPlayer->renderData.hierarchyNodes2[torsoIdx].y = 0.0f;
            if (neckIdx >= 0 && neckIdx < maxNodes)
                pPlayer->renderData.hierarchyNodes2[neckIdx].y = 0.0f;
        }
        sithActor_SetHeadPYR(pPlayer, &pPlayer->actorParams.headPYR);
    }
}

static int rp_is_seated_gun(SithThing* pPlayer)
{
    if (!pPlayer || pPlayer->type != SITH_THING_PLAYER || !pPlayer->actorParams.pPlayer)
        return 0;
    int holstered = (pPlayer == rp_get_local_player()) ? s_rp.holstered : 0;
    int curWeap = sithInventory_GetCurrentWeapon(pPlayer);
    return jkRoleplay_IsSeatedGunWeapon(curWeap, holstered, Main_bMotsCompat ? 1 : 0);
}

static void rp_ensure_armed_stand_track(SithThing* pPlayer)
{
    if (!pPlayer || !pPlayer->pPuppetClass || !pPlayer->puppet || !pPlayer->renderData.puppet)
        return;

    /* Ensure Gun/Armed majorMode (1) so kystand2.key holds the weapon ready underneath */
    if (pPlayer->puppet->field_0 != 1 || pPlayer->puppet->majorMode != 1) {
        sithPuppet_SetArmedMode(pPlayer, 1);
        pPlayer->puppet->field_4 = 0;
        pPlayer->puppet->majorMode = 1;
    }

    SithPuppetClassSubmode* standAnim = &pPlayer->pPuppetClass->modes[pPlayer->puppet->majorMode].keyframe[SITH_ANIM_STAND];
    if (!standAnim->keyframe)
        return;

    rdPuppet* pup = pPlayer->renderData.puppet;
    int ot = pPlayer->puppet->otherTrack;
    if (ot >= 0 && ot < RDPUPPET_MAX_TRACKS &&
        (pup->aTracks[ot].status & 2) &&
        pup->aTracks[ot].keyframe == standAnim->keyframe) {
        pPlayer->puppet->playingAnim = standAnim;
        pPlayer->puppet->currentAnimation = SITH_ANIM_STAND;
        return;
    }

    if (ot >= 0 && ot < RDPUPPET_MAX_TRACKS && ot != s_rp.poseTrack && ot != s_rp.emoteTrack) {
        if (pup->aTracks[ot].keyframe) {
            rdPuppet_RemoveTrack(pup, ot);
        }
        pPlayer->puppet->otherTrack = -1;
    }

    rp_ensure_free_puppet_track(pup, s_rp.poseTrack);
    pPlayer->puppet->otherTrack = sithPuppet_PlayKey(
        pup,
        standAnim->keyframe,
        standAnim->lowPri,
        standAnim->highPri,
        standAnim->flags,
        sithPuppet_DefaultCallback
    );
    pPlayer->puppet->playingAnim = standAnim;
    pPlayer->puppet->currentAnimation = SITH_ANIM_STAND;
}

static void rp_apply_sit_pose_track(SithThing* pPlayer, int wantArmed)
{
    if (!pPlayer || !pPlayer->renderData.puppet) return;

    rp_stop_track(pPlayer, &s_rp.poseTrack, &s_rp.poseTrackGuid, 0.0f);

    if (wantArmed) {
        rp_ensure_armed_stand_track(pPlayer);
        rdKeyframe* kfArmed = rp_load_keyframe_exact(JKRP_KEY_SIT_ARMED);
        if (kfArmed) {
            s_rp.poseTrack = rp_play_keyframe_on_thing(
                pPlayer,
                kfArmed,
                JKRP_SIT_ARMED_LOW_PRI,
                JKRP_SIT_ARMED_HIGH_PRI,
                JKRP_SIT_ARMED_FLAGS,
                s_rp.emoteTrack,
                &s_rp.poseTrackGuid
            );
            s_rp.seatedArmed = 1;
            return;
        }
    }

    const jkRpEmoteSpec* sitSpec = jkRoleplay_GetEmoteSpec(JKRP_EMOTE_SIT);
    rdKeyframe* kf = rp_load_keyframe_with_stock_fallback(sitSpec);
    if (kf) {
        s_rp.poseTrack = rp_play_keyframe_on_thing(
            pPlayer,
            kf,
            sitSpec->lowPri,
            sitSpec->highPri,
            sitSpec->playFlags,
            s_rp.emoteTrack,
            &s_rp.poseTrackGuid
        );
    }
    s_rp.seatedArmed = 0;
}

static void rp_place_player_locked(SithThing* pPlayer, const rdVector3* pPos, const rdMatrix34* pOrient)
{
    if (!pPlayer || !pPos || !pOrient) return;

    sithPhysics_ResetThingMovement(pPlayer);
    sithThing_DetachThing(pPlayer);

    pPlayer->physicsParams.flags &= ~SITH_PF_USEGRAVITY;
    pPlayer->physicsParams.flags |= SITH_PF_NOTHRUST;
    pPlayer->collide = 0;

    SithSector* destSector = pPlayer->sector;
    if (destSector) {
        rdVector3 targetCopy = *pPos;
        SithSector* found = sithCollision_FindSectorInRadius(destSector, &pPlayer->position, &targetCopy, 0.0f);
        if (found) destSector = found;
    }

    rdVector3 posCopy = *pPos;
    rdMatrix34 oriCopy = *pOrient;
    sithThing_SetPositionAndOrient(pPlayer, &posCopy, &oriCopy);
    if (destSector && destSector != pPlayer->sector) {
        sithThing_SetSector(pPlayer, destSector, 0);
    }

    rdVector_Copy3(&s_rp.lockedPos, &pPlayer->position);
    rdMatrix_Copy34(&s_rp.lockedOrient, &pPlayer->orient);
    s_rp.lockTransform = 1;
}

static int rp_enter_floor_pose(SithThing* pPlayer, const jkRpEmoteSpec* spec, int announce, int preserveFurniturePlacement)
{
    if (!pPlayer || !spec || !rp_is_player_alive(pPlayer) || rp_is_in_duel(pPlayer)) return 0;

    if (pPlayer == rp_get_local_player()) {
        rp_save_standing_state(pPlayer);

        if (!preserveFurniturePlacement) {
            /* Release any prior furniture target cleanly */
            s_rp.hasTargetThing = 0;
            s_rp.targetThingIdx = -1;
            s_rp.targetThingSig = 0;
            s_rp.targetFurnClass = JKRP_FURN_NONE;
            s_rp.targetModel[0] = '\0';
            s_rp.targetWasCapturedToilet = 0;
        }

        rp_stop_track(pPlayer, &s_rp.emoteTrack, &s_rp.emoteTrackGuid, 0.0f);
        rp_stop_track(pPlayer, &s_rp.poseTrack, &s_rp.poseTrackGuid, 0.0f);

        /* Restore standing exit height ONLY when leaving a chair/bed into a floor pose,
         * NOT when a furniture COG (rp_furniture.cog) is refining a seated pose in place! */
        if (!preserveFurniturePlacement && s_rp.lockTransform && s_rp.exitSector) {
            rdVector3 posCopy = s_rp.exitPos;
            rdMatrix34 oriCopy = s_rp.exitOrient;
            sithThing_SetPositionAndOrient(pPlayer, &posCopy, &oriCopy);
            if (pPlayer->sector != s_rp.exitSector)
                sithThing_SetSector(pPlayer, s_rp.exitSector, 0);
        } else if (preserveFurniturePlacement && pPlayer->sector) {
            rdVector3 curPos = pPlayer->position;
            SithSector* found = sithCollision_FindSectorInRadius(pPlayer->sector, &s_rp.lockedPos, &curPos, 0.0f);
            if (found && found != pPlayer->sector)
                sithThing_SetSector(pPlayer, found, 0);
        }

        sithPhysics_ResetThingMovement(pPlayer);
        rdVector_Copy3(&s_rp.lockedPos, &pPlayer->position);
        rdMatrix_Copy34(&s_rp.lockedOrient, &pPlayer->orient);
        s_rp.lockTransform = 1;

        /* Adjust 1st-person eye height for low floor poses */
        if (spec->poseId == JKRP_POSE_SLEEP) {
            pPlayer->actorParams.eyeOffset.z = -0.085f;
            rp_reset_head_yaw(pPlayer);
            rp_zero_sleep_spine(pPlayer);
        } else if (spec->poseId == JKRP_POSE_SIT) {
            pPlayer->actorParams.eyeOffset.z = 0.020f;
            rp_reset_head_yaw(pPlayer);
        } else if (spec->poseId == JKRP_POSE_SITGROUND) {
            pPlayer->actorParams.eyeOffset.z = 0.005f;
            rp_reset_head_yaw(pPlayer);
        } else if (spec->poseId == JKRP_POSE_MEDITATE || spec->poseId == JKRP_POSE_KNEEL) {
            pPlayer->actorParams.eyeOffset.z = 0.005f;
            rp_reset_head_yaw(pPlayer);
        } else {
            rdVector_Copy3(&pPlayer->actorParams.eyeOffset, &s_rp.savedEyeOffset);
            rp_reset_head_yaw(pPlayer);
        }

        if (spec->poseId == JKRP_POSE_SIT) {
            rp_apply_sit_pose_track(pPlayer, rp_is_seated_gun(pPlayer));
        } else {
            s_rp.seatedArmed = 0;
            rdKeyframe* kf = rp_load_keyframe_with_stock_fallback(spec);
            if (kf) {
                s_rp.poseTrack = rp_play_keyframe_on_thing(pPlayer, kf, spec->lowPri, spec->highPri, spec->playFlags, -1, &s_rp.poseTrackGuid);
            }
        }

        s_rp.pose = (int)spec->poseId;
        s_rp.activeEmoteId = (int)spec->emoteId;
        s_rp.poseStartMs = sithTime_g_msecGameTime;

        rp_maybe_auto_thirdperson(pPlayer);

        if (announce && spec->actionText) {
            char nameBuf[96], msg[256];
            rp_get_display_name(nameBuf, sizeof(nameBuf));
            snprintf(msg, sizeof(msg), "* %s %s *", nameBuf, spec->actionText);
            rp_notify(msg, 1);
        }
        return 1;
    }

    /* Non-local thing (e.g. called from COG on an NPC/actor) */
    rdKeyframe* kf = rp_load_keyframe_with_stock_fallback(spec);
    if (!kf || !pPlayer->renderData.puppet) return 0;
    return rp_play_keyframe_on_thing(pPlayer, kf, spec->lowPri, spec->highPri, spec->playFlags, -1, NULL) >= 0;
}

static int rp_sit_on_ledge(SithThing* pPlayer, const rdVector3* pHitPos, const rdVector3* pApproachPos)
{
    if (!pPlayer || !pHitPos || !rp_is_player_alive(pPlayer) || rp_is_in_duel(pPlayer)) return 0;
    rp_save_standing_state(pPlayer);

    rp_stop_track(pPlayer, &s_rp.emoteTrack, &s_rp.emoteTrackGuid, 0.0f);
    rp_stop_track(pPlayer, &s_rp.poseTrack, &s_rp.poseTrackGuid, 0.0f);

    rdVector3 targetPos;
    targetPos.x = pHitPos->x;
    targetPos.y = pHitPos->y;
    targetPos.z = pHitPos->z - JKRP_SIT_HIP_BOTTOM_Z;

    /* Face toward player's approach side */
    flex_t fx = pApproachPos ? (pApproachPos->x - pHitPos->x) : -pPlayer->orient.lvec.x;
    flex_t fy = pApproachPos ? (pApproachPos->y - pHitPos->y) : -pPlayer->orient.lvec.y;
    rdMatrix34 targetOrient;
    rp_build_upright_orient(&targetOrient, fx, fy);

    rp_place_player_locked(pPlayer, &targetPos, &targetOrient);
    pPlayer->actorParams.eyeOffset.z = 0.020f;
    rp_reset_head_yaw(pPlayer);

    s_rp.hasTargetThing = 0;
    s_rp.targetThingIdx = -1;
    s_rp.targetThingSig = 0;
    s_rp.targetFurnClass = JKRP_FURN_SEAT;
    snprintf(s_rp.targetModel, sizeof(s_rp.targetModel), "ledge");
    s_rp.targetWasCapturedToilet = 0;

    rp_apply_sit_pose_track(pPlayer, rp_is_seated_gun(pPlayer));

    s_rp.pose = JKRP_POSE_SIT;
    s_rp.activeEmoteId = JKRP_EMOTE_SIT;
    s_rp.poseStartMs = sithTime_g_msecGameTime;

    rp_maybe_auto_thirdperson(pPlayer);
    rp_notify_local("Sitting on Ledge.");
    return 1;
}

int jkRoleplay_SitOnThing(SithThing* pPlayer, SithThing* pTarget, const rdVector3* pWorldHitPos)
{
    if (!jkRoleplay_IsOn()) return 0;
    if (!pPlayer || !pTarget || !rp_is_player_alive(pPlayer) || rp_is_in_duel(pPlayer)) return 0;

    jkRpFurnitureClass fclass = rp_classify_thing(pTarget);
    if (fclass == JKRP_FURN_NONE) {
        /* Explicit COG call rpSitOnThing can still sit on any static model thing */
        fclass = JKRP_FURN_SEAT;
    }

    int isBed = (fclass == JKRP_FURN_BED);
    const jkRpEmoteSpec* spec = jkRoleplay_GetEmoteSpec(isBed ? JKRP_EMOTE_SLEEP : JKRP_EMOTE_SIT);

    /* Convert player/hit point to target-local coordinates for multi-seat & bench side solving */
    rdVector3 refWorld = pWorldHitPos ? *pWorldHitPos : pPlayer->position;
    rdVector3 deltaW;
    rdVector_Sub3(&deltaW, &refWorld, &pTarget->position);
    float localRefX = (float)rdVector_Dot3(&deltaW, &pTarget->orient.rvec);
    float localRefY = (float)rdVector_Dot3(&deltaW, &pTarget->orient.lvec);

    /* For backless benches, use player position (not hit point) for approach side if available */
    rdVector3 appDeltaW;
    rdVector_Sub3(&appDeltaW, &pPlayer->position, &pTarget->position);
    float localAppX = (float)rdVector_Dot3(&appDeltaW, &pTarget->orient.rvec);
    float localAppY = (float)rdVector_Dot3(&appDeltaW, &pTarget->orient.lvec);

    jkRpFurnitureGeom geom;
    memset(&geom, 0, sizeof(geom));
    int solved = 0;
    if (pTarget->renderData.type == RD_THING_MODEL3 && pTarget->renderData.model3) {
        solved = rp_analyze_rdmodel3(pTarget->renderData.model3, fclass, 1, localRefX, localRefY, &geom);
        /* For backless elongated benches, refine facing side using player approach position */
        if (solved && !geom.hasBackrest && !isBed && fabsf(geom.width - geom.depth) > 0.05f) {
            if (geom.longAxisIsX) {
                geom.localFaceX = 0.0f;
                geom.localFaceY = (localAppY >= geom.centerY) ? 1.0f : -1.0f;
            } else {
                geom.localFaceX = (localAppX >= geom.centerX) ? 1.0f : -1.0f;
                geom.localFaceY = 0.0f;
            }
        }
    }

    rdVector3 localSeat = { 0.0f, 0.0f, 0.0f };
    if (solved) {
        localSeat.x = geom.localSeatX;
        localSeat.y = geom.localSeatY;
        localSeat.z = geom.seatZ;
    }

    /* Transform local seat point to world space: world = target->position + orient * localSeat */
    rdVector3 worldSeat;
    rdMatrix_TransformVector34(&worldSeat, &localSeat, &pTarget->orient);
    rdVector_Add3Acc(&worldSeat, &pTarget->position);

    rdVector3 targetPos;
    targetPos.x = worldSeat.x;
    targetPos.y = worldSeat.y;
    targetPos.z = worldSeat.z - (isBed ? JKRP_SLEEP_BACK_Z : JKRP_SIT_HIP_BOTTOM_Z);

    rdMatrix34 targetOrient;
    if (solved && !geom.preservePlayerFacing) {
        rdVector3 localFace = { geom.localFaceX, geom.localFaceY, 0.0f };
        rdVector3 worldFace;
        rdMatrix_TransformVector34(&worldFace, &localFace, &pTarget->orient);
        rp_build_upright_orient(&targetOrient, worldFace.x, worldFace.y);
    } else {
        rp_build_upright_orient(&targetOrient, pPlayer->orient.lvec.x, pPlayer->orient.lvec.y);
    }

    if (pPlayer == rp_get_local_player()) {
        rp_save_standing_state(pPlayer);
        rp_stop_track(pPlayer, &s_rp.emoteTrack, &s_rp.emoteTrackGuid, 0.0f);
        rp_stop_track(pPlayer, &s_rp.poseTrack, &s_rp.poseTrackGuid, 0.0f);

        rp_place_player_locked(pPlayer, &targetPos, &targetOrient);
        pPlayer->actorParams.eyeOffset.z = isBed ? -0.085f : 0.020f;
        rp_reset_head_yaw(pPlayer);
        if (isBed) {
            rp_zero_sleep_spine(pPlayer);
        }

        s_rp.hasTargetThing = 1;
        s_rp.targetThingIdx = (int)pTarget->idx;
        s_rp.targetThingSig = pTarget->signature;
        s_rp.targetFurnClass = fclass;
        snprintf(s_rp.targetModel, sizeof(s_rp.targetModel), "%s", rp_get_model_name(pTarget));
        s_rp.targetWasCapturedToilet = (fclass == JKRP_FURN_TOILET && (pTarget->flags & SITH_TF_CAPTURED)) ? 1 : 0;

        if (!isBed) {
            rp_apply_sit_pose_track(pPlayer, rp_is_seated_gun(pPlayer));
        } else {
            s_rp.seatedArmed = 0;
            rdKeyframe* kf = rp_load_keyframe_with_stock_fallback(spec);
            if (kf) {
                s_rp.poseTrack = rp_play_keyframe_on_thing(pPlayer, kf, spec->lowPri, spec->highPri, spec->playFlags, -1, &s_rp.poseTrackGuid);
            }
        }

        s_rp.pose = isBed ? JKRP_POSE_SLEEP : JKRP_POSE_SIT;
        s_rp.activeEmoteId = (int)spec->emoteId;
        s_rp.poseStartMs = sithTime_g_msecGameTime;

        rp_maybe_auto_thirdperson(pPlayer);

        const char* disp = jkRoleplay_GetFurnitureDisplayName(rp_get_model_name(pTarget), rp_get_template_name(pTarget), fclass);
        char msg[128];
        snprintf(msg, sizeof(msg), "%s on %s.", isBed ? "Sleeping" : "Sitting", disp);
        rp_notify_local(msg);
        return 1;
    }

    /* Non-local thing (COG-driven NPC/other player) */
    sithThing_SetPositionAndOrient(pPlayer, &targetPos, &targetOrient);
    if (!isBed && rp_is_seated_gun(pPlayer) && pPlayer->renderData.puppet) {
        rdKeyframe* kfArmed = rp_load_keyframe_exact(JKRP_KEY_SIT_ARMED);
        if (kfArmed) {
            rp_play_keyframe_on_thing(pPlayer, kfArmed, JKRP_SIT_ARMED_LOW_PRI, JKRP_SIT_ARMED_HIGH_PRI, JKRP_SIT_ARMED_FLAGS, -1, NULL);
            return 1;
        }
    }
    rdKeyframe* kf = rp_load_keyframe_with_stock_fallback(spec);
    if (kf && pPlayer->renderData.puppet) {
        rp_play_keyframe_on_thing(pPlayer, kf, spec->lowPri, spec->highPri, spec->playFlags, -1, NULL);
    }
    return 1;
}

int jkRoleplay_StandUp(SithThing* pPlayer)
{
    if (!pPlayer) pPlayer = rp_get_local_player();
    if (!pPlayer) return 0;

    if (pPlayer != rp_get_local_player()) {
        if (pPlayer->renderData.puppet) {
            sithPuppet_ResetTrack(pPlayer);
        }
        return 1;
    }

    if (s_rp.pose == JKRP_POSE_NONE && !s_rp.hasSavedState)
        return 0;

    /* Toilet flush bonus on stand-up! */
    if (s_rp.hasTargetThing && s_rp.targetWasCapturedToilet) {
        SithThing* toilet = rp_validate_thing_ref(s_rp.targetThingIdx, s_rp.targetThingSig);
        if (toilet && (toilet->flags & SITH_TF_CAPTURED)) {
            sithCog_ThingSendMessage(toilet, pPlayer, SITH_MESSAGE_ACTIVATE);
        }
    }

    rp_stop_track(pPlayer, &s_rp.emoteTrack, &s_rp.emoteTrackGuid, 0.1f);
    rp_stop_track(pPlayer, &s_rp.poseTrack, &s_rp.poseTrackGuid, 0.15f);

    if (s_rp.hasSavedState) {
        pPlayer->physicsParams.flags = s_rp.savedPhysicsFlags;
        pPlayer->collide = s_rp.savedCollide;
        rdVector_Copy3(&pPlayer->actorParams.eyeOffset, &s_rp.savedEyeOffset);

        /* Restore safe standing exit position if we moved onto furniture/ledge */
        if (s_rp.hasTargetThing || s_rp.targetFurnClass != JKRP_FURN_NONE) {
            rdVector3 restorePos = s_rp.exitPos;
            rdMatrix34 restoreOri = s_rp.exitOrient;
            sithThing_SetPositionAndOrient(pPlayer, &restorePos, &restoreOri);
            if (s_rp.exitSector && sithWorld_g_pCurrentWorld &&
                s_rp.exitSector >= sithWorld_g_pCurrentWorld->aSectors &&
                s_rp.exitSector < sithWorld_g_pCurrentWorld->aSectors + sithWorld_g_pCurrentWorld->numSectors) {
                sithThing_SetSector(pPlayer, s_rp.exitSector, 0);
            }
        }

        sithPhysics_ResetThingMovement(pPlayer);
        sithPhysics_FindFloor(pPlayer, 1);

        if (s_rp.switchedCamOnPose && !s_rp.orbitCam) {
            if (s_rp.savedCamIdx >= 0 && s_rp.savedCamIdx < 2) {
                sithCamera_SetCurrentCamera(&sithCamera_g_aCameras[s_rp.savedCamIdx]);
            }
        }
    }

    s_rp.pose = JKRP_POSE_NONE;
    s_rp.activeEmoteId = JKRP_EMOTE_NONE;
    s_rp.seatedArmed = 0;
    s_rp.hasSavedState = 0;
    s_rp.lockTransform = 0;
    s_rp.hasTargetThing = 0;
    s_rp.targetThingIdx = -1;
    s_rp.targetThingSig = 0;
    s_rp.targetFurnClass = JKRP_FURN_NONE;
    s_rp.targetModel[0] = '\0';
    s_rp.targetWasCapturedToilet = 0;
    s_rp.switchedCamOnPose = 0;

    rp_reset_head_yaw(pPlayer);

    return 1;
}

int jkRoleplay_GetPose(SithThing* pThing)
{
    if (!jkRoleplay_IsOn()) return JKRP_POSE_NONE;
    if (!pThing || pThing == rp_get_local_player())
        return s_rp.pose;
    return JKRP_POSE_NONE;
}

int jkRoleplay_SetPose(SithThing* pThing, int poseId)
{
    if (!jkRoleplay_IsOn()) return 0;
    if (!pThing) pThing = rp_get_local_player();
    if (!pThing) return 0;

    if (poseId <= JKRP_POSE_NONE) {
        return jkRoleplay_StandUp(pThing);
    }

    if (!rp_is_player_alive(pThing)) return 0;

    const jkRpEmoteSpec* spec = jkRoleplay_GetSpecForPose(poseId);
    if (!spec) return 0;
    int preserveFurniture = (pThing == rp_get_local_player() && s_rp.hasTargetThing) ? 1 : 0;
    return rp_enter_floor_pose(pThing, spec, 0, preserveFurniture);
}

int jkRoleplay_PlayEmote(SithThing* pThing, int emoteId)
{
    if (!jkRoleplay_IsOn()) return 0;
    if (!pThing) pThing = rp_get_local_player();
    if (!pThing || !rp_is_player_alive(pThing) || rp_is_in_duel(pThing)) return 0;

    const jkRpEmoteSpec* spec = jkRoleplay_GetEmoteSpec(emoteId);
    if (!spec) return 0;

    /* Locked full-body poses route through pose system */
    if (spec->isLockedPose) {
        return rp_enter_floor_pose(pThing, spec, 1, 0);
    }

    /* Upper-body layered emote (TYPE 0x000F, prio 5, highPri 7, flag 0x28):
     * Layers CLEANLY on top of seated legs without standing up! */
    rdKeyframe* kf = rp_load_keyframe_with_stock_fallback(spec);
    if (!kf || !pThing->renderData.puppet) return 0;

    if (pThing == rp_get_local_player()) {
        int wasLocked = jkRoleplay_IsLockedPoseId(s_rp.pose);
        if (!spec->isUpperBody && wasLocked) {
            /* Full-body one-shot (e.g. /bow) stands up cleanly first */
            jkRoleplay_StandUp(pThing);
            wasLocked = 0;
        }

        rp_stop_track(pThing, &s_rp.emoteTrack, &s_rp.emoteTrackGuid, 0.0f);
        int protectedTrack = wasLocked ? s_rp.poseTrack : -1;
        s_rp.emoteTrack = rp_play_keyframe_on_thing(pThing, kf, spec->lowPri, spec->highPri, spec->playFlags, protectedTrack, &s_rp.emoteTrackGuid);
        s_rp.activeEmoteId = (int)spec->emoteId;
        if (!wasLocked) {
            s_rp.pose = JKRP_POSE_EMOTE;
            s_rp.poseStartMs = sithTime_g_msecGameTime;
        }

        if (spec->actionText) {
            char nameBuf[96], msg[256];
            rp_get_display_name(nameBuf, sizeof(nameBuf));
            snprintf(msg, sizeof(msg), "* %s %s *", nameBuf, spec->actionText);
            rp_notify(msg, 1);
        }
        return s_rp.emoteTrack >= 0;
    }

    return rp_play_keyframe_on_thing(pThing, kf, spec->lowPri, spec->highPri, spec->playFlags, -1, NULL) >= 0;
}

/* =========================================================================
 * Furniture & Ledge Look Probe (Shared by Activate & HUD Context Prompts)
 * ========================================================================= */

typedef struct jkRpProbeResult {
    int found;
    int isLedge;
    SithThing* pThing;
    jkRpFurnitureClass furnClass;
    rdVector3 hitPos;
    flex_t distance;
} jkRpProbeResult;

static int rp_check_ledge_headroom(SithSector* pStartSector, const rdVector3* pHitPos)
{
    if (!pStartSector || !pHitPos) return 1;
    rdVector3 start = *pHitPos;
    start.z += 0.01f;
    rdVector3 up = { 0.0f, 0.0f, 1.0f };
    sithCollision_SearchForCollisions(pStartSector, NULL, &start, &up, 0.095f, 0.015f, RAYCAST_2);
    int blocked = 0;
    for (SithCollision* res = sithCollision_PopStack(); res; res = sithCollision_PopStack()) {
        if ((res->type & SITHCOLLISION_WORLD) && res->distance < 0.09f) {
            blocked = 1;
            break;
        }
    }
    sithCollision_DecreaseStackLevel();
    return !blocked;
}

static flex_t rp_surface_exact_z(const SithSurface* surf, const rdVector3* pSphereHitPos)
{
    if (surf && sithWorld_g_pCurrentWorld && sithWorld_g_pCurrentWorld->aVertices &&
        surf->surfaceInfo.face.vertexPosIdx && surf->surfaceInfo.face.numVertices > 0) {
        double zSum = 0.0;
        uint32_t valid = 0;
        for (uint32_t i = 0; i < surf->surfaceInfo.face.numVertices; ++i) {
            int vi = surf->surfaceInfo.face.vertexPosIdx[i];
            if (vi >= 0 && vi < (int)sithWorld_g_pCurrentWorld->numVertices) {
                zSum += (double)sithWorld_g_pCurrentWorld->aVertices[vi].z;
                ++valid;
            }
        }
        if (valid > 0) {
            return (flex_t)(zSum / (double)valid);
        }
    }
    /* Subtract 0.025f sphere-sweep radius when falling back to ray hit center */
    return pSphereHitPos ? (pSphereHitPos->z - 0.025f) : 0.0f;
}

static void rp_ray_probe_single(
    SithThing* pPlayer,
    SithSector* pEyeSector,
    const rdVector3* pEyePos,
    const rdVector3* pLookDir,
    flex_t reach,
    jkRpProbeResult* outBest
)
{
    if (!pPlayer || !pEyeSector || !pEyePos || !pLookDir || !outBest) return;

    flex_t floorZ = rp_player_floor_z(pPlayer);
    sithCollision_SearchForCollisions(pEyeSector, pPlayer, pEyePos, pLookDir, reach, 0.025f, RAYCAST_2);

    SithSector* curSector = pEyeSector;
    for (SithCollision* res = sithCollision_PopStack(); res; res = sithCollision_PopStack()) {
        if (res->type & SITHCOLLISION_ADJOINCROSS) {
            if (res->surface && res->surface->pAdjoin && res->surface->pAdjoin->sector) {
                curSector = res->surface->pAdjoin->sector;
            }
            continue;
        }

        if (res->type & SITHCOLLISION_THING) {
            SithThing* t = res->pThingCollided;
            jkRpFurnitureClass fc = rp_classify_thing(t);
            if (fc != JKRP_FURN_NONE) {
                if (!outBest->found || outBest->isLedge || res->distance < outBest->distance) {
                    outBest->found = 1;
                    outBest->isLedge = 0;
                    outBest->pThing = t;
                    outBest->furnClass = fc;
                    rdVector_Copy3(&outBest->hitPos, pEyePos);
                    rdVector_ScaleAdd3Acc(&outBest->hitPos, pLookDir, res->distance);
                    outBest->distance = res->distance;
                }
                break;
            }
            /* Stop if we hit an opaque solid non-furniture thing first */
            if (t && t->type != SITH_THING_ITEM && t->type != SITH_THING_WEAPON) {
                break;
            }
        } else if (res->type & SITHCOLLISION_WORLD) {
            SithSurface* surf = res->surface;
            if (surf && !(surf->flags & SITH_SURFACE_COG_LINKED) &&
                !((pPlayer->attach_flags & SITH_ATTACH_SURFACE) && pPlayer->attachedSurface == surf)) {
                flex_t nz = surf->surfaceInfo.face.normal.z;
                if (nz > 0.92f) {
                    rdVector3 hitPt;
                    rdVector_Copy3(&hitPt, pEyePos);
                    rdVector_ScaleAdd3Acc(&hitPt, pLookDir, res->distance);
                    flex_t surfZ = rp_surface_exact_z(surf, &hitPt);
                    flex_t dz = surfZ - floorZ;
                    if (dz >= 0.032f && dz <= 0.110f) {
                        hitPt.z = surfZ;
                        if (!outBest->found || (outBest->isLedge && res->distance < outBest->distance)) {
                            outBest->found = 1;
                            outBest->isLedge = 1;
                            outBest->pThing = NULL;
                            outBest->furnClass = JKRP_FURN_SEAT;
                            outBest->hitPos = hitPt;
                            outBest->distance = res->distance;
                        }
                    }
                }
            }
            break;
        }
    }
    sithCollision_DecreaseStackLevel();

    /* Verify headroom for world-arch ledge candidates outside the active collision stack */
    if (outBest->found && outBest->isLedge) {
        if (!rp_check_ledge_headroom(curSector ? curSector : pEyeSector, &outBest->hitPos)) {
            memset(outBest, 0, sizeof(*outBest));
        }
    }
}

static void rp_probe_look_target(SithThing* pPlayer, jkRpProbeResult* outResult)
{
    memset(outResult, 0, sizeof(*outResult));
    if (!pPlayer || !pPlayer->sector) return;

    rdMatrix34 lookMat;
    rdMatrix_Copy34(&lookMat, &pPlayer->orient);
    rdVector3 eyePos = pPlayer->position;
    if (pPlayer->type == SITH_THING_ACTOR || pPlayer->type == SITH_THING_PLAYER) {
        rdMatrix_PreRotate34(&lookMat, &pPlayer->actorParams.headPYR);
        rdVector_Add3Acc(&eyePos, &pPlayer->actorParams.eyeOffset);
    }

    SithSector* eyeSector = sithCollision_FindSectorInRadius(pPlayer->sector, &pPlayer->position, &eyePos, 0.0f);
    if (!eyeSector) eyeSector = pPlayer->sector;

    /* Primary ray along exact look vector (0.26 JKU) */
    rp_ray_probe_single(pPlayer, eyeSector, &eyePos, &lookMat.lvec, 0.26f, outResult);
    if (outResult->found && !outResult->isLedge)
        return;

    /* Downward-tilted fallback rays (-22 deg and -36 deg, reach 0.28 JKU) for low sofas, beds, benches & barstools */
    static const flex_t kDownPitches[2] = { -22.0f, -36.0f };
    for (int i = 0; i < 2; ++i) {
        rdMatrix34 downMat = lookMat;
        rdVector3 downRot = { kDownPitches[i], 0.0f, 0.0f };
        rdMatrix_PreRotate34(&downMat, &downRot);
        jkRpProbeResult downRes;
        memset(&downRes, 0, sizeof(downRes));
        rp_ray_probe_single(pPlayer, eyeSector, &eyePos, &downMat.lvec, 0.28f, &downRes);
        if (downRes.found && (!outResult->found || (!downRes.isLedge && outResult->isLedge))) {
            *outResult = downRes;
            if (!outResult->isLedge) return;
        }
    }
}

/* =========================================================================
 * Activate Hooks (Strict Precedence Contract)
 * ========================================================================= */

int jkRoleplay_PreActivate(SithThing* pPlayer)
{
    if (!jkRoleplay_IsOn() || !pPlayer) return 0;
    if (pPlayer == rp_get_local_player() && jkRoleplay_IsLockedPoseId(s_rp.pose)) {
        jkRoleplay_StandUp(pPlayer);
        return 1;
    }
    return 0;
}

int jkRoleplay_IsDoorLocked(SithThing* pThing)
{
    if (!jkRoleplay_IsOn() || !pThing) return 0;
    if (jkRoleplay_LockTableIsLocked(&s_rp.doorLocks, (int)pThing->idx, pThing->signature)) {
        rp_notify_local("Door is locked.");
        return 1;
    }
    return 0;
}

int jkRoleplay_ShouldInterceptCapturedThing(SithThing* pThing)
{
    if (!jkRoleplay_IsOn() || !pThing) return 0;
    /* Only toilet2.3do / soundpot / toilet / shitter intercepts SITH_TF_CAPTURED on Activate;
     * every other captured thing (Drazen secret bed #79, doors, switches, wardrobes, casinos) runs untouched! */
    return rp_classify_thing(pThing) == JKRP_FURN_TOILET;
}

int jkRoleplay_TryActivateFallback(
    SithThing* pPlayer,
    SithThing* pHitThing,
    const rdVector3* pHitThingPos,
    SithSurface* pHitSurface,
    const rdVector3* pHitSurfacePos,
    const rdVector3* pEyePos,
    const rdVector3* pLookDir,
    SithSector* pEyeSector
)
{
    if (!jkRoleplay_IsOn() || !pPlayer || pPlayer != rp_get_local_player() ||
        !rp_is_player_alive(pPlayer) || rp_is_in_duel(pPlayer))
        return 0;

    /* 1. Direct furniture hit from the stock Activate ray */
    if (pHitThing && rp_classify_thing(pHitThing) != JKRP_FURN_NONE) {
        return jkRoleplay_SitOnThing(pPlayer, pHitThing, pHitThingPos);
    }

    /* 2. Extended 0.26/0.28 JKU + downward-tilted (-22 deg, -36 deg) probe matching HUD prompts */
    jkRpProbeResult probe;
    rp_probe_look_target(pPlayer, &probe);
    (void)pEyePos;
    (void)pLookDir;
    (void)pEyeSector;

    if (probe.found && !probe.isLedge && probe.pThing) {
        return jkRoleplay_SitOnThing(pPlayer, probe.pThing, &probe.hitPos);
    }

    /* 3. World-architecture elevated ledge fallback (from stock hit or extended probe) */
    if (pHitSurface && pHitSurfacePos && !(pHitSurface->flags & SITH_SURFACE_COG_LINKED) &&
        !((pPlayer->attach_flags & SITH_ATTACH_SURFACE) && pPlayer->attachedSurface == pHitSurface)) {
        flex_t nz = pHitSurface->surfaceInfo.face.normal.z;
        rdVector3 surfPos = *pHitSurfacePos;
        surfPos.z = rp_surface_exact_z(pHitSurface, pHitSurfacePos);
        flex_t dz = surfPos.z - rp_player_floor_z(pPlayer);
        if (nz > 0.92f && dz >= 0.032f && dz <= 0.110f &&
            rp_check_ledge_headroom(pHitSurface->pSector ? pHitSurface->pSector : pPlayer->sector, &surfPos)) {
            return rp_sit_on_ledge(pPlayer, &surfPos, &pPlayer->position);
        }
    }

    if (probe.found && probe.isLedge) {
        return rp_sit_on_ledge(pPlayer, &probe.hitPos, &pPlayer->position);
    }

    return 0;
}

/* =========================================================================
 * Puppet, Controls, Walk, Holster, Peace, Camera Hooks
 * ========================================================================= */

int jkRoleplay_ShouldSuppressLocomotion(SithThing* pThing)
{
    if (!jkRoleplay_IsOn() || !pThing) return 0;
    if (pThing == rp_get_local_player() && jkRoleplay_IsLockedPoseId(s_rp.pose))
        return 1;
    return 0;
}

int jkRoleplay_ShouldLockTorsoPitch(SithThing* pThing)
{
    if (!jkRoleplay_IsOn() || !pThing) return 0;
    if (pThing == rp_get_local_player() && s_rp.pose == JKRP_POSE_SLEEP)
        return 1;
    return 0;
}

int jkRoleplay_IsSeatedSwivelAllowed(SithThing* pThing)
{
    if (!jkRoleplay_IsOn() || !pThing) return 0;
    if (pThing == rp_get_local_player() &&
        (s_rp.pose == JKRP_POSE_SIT || s_rp.pose == JKRP_POSE_SITGROUND))
        return 1;
    return 0;
}

int jkRoleplay_ShouldBlockWeaponFire(SithThing* pPlayer)
{
    if (!jkRoleplay_IsOn() || !pPlayer) return 0;
    if (jkRoleplay_IsHolstered(pPlayer)) return 1;
    if (pPlayer == rp_get_local_player()) {
        if (s_rp.pose == JKRP_POSE_SLEEP ||
            s_rp.pose == JKRP_POSE_MEDITATE ||
            s_rp.pose == JKRP_POSE_KNEEL ||
            s_rp.pose == JKRP_POSE_LEAN ||
            s_rp.pose == JKRP_POSE_SURRENDER)
            return 1;
        /* While seated, ranged guns (2..9) fire freely; block melee punch/saber audio */
        if ((s_rp.pose == JKRP_POSE_SIT || s_rp.pose == JKRP_POSE_SITGROUND) && !rp_is_seated_gun(pPlayer))
            return 1;
    }
    return 0;
}

int jkRoleplay_IsLocalWalking(void)
{
    if (!jkRoleplay_IsOn() || !s_rp.walkMode) return 0;
    if (rp_is_in_duel(rp_get_local_player())) return 0;
    return 1;
}

void jkRoleplay_SetWalking(SithThing* pPlayer, int enabled)
{
    if (!jkRoleplay_IsOn() && enabled) return;
    if (pPlayer && pPlayer != rp_get_local_player()) return;
    s_rp.walkMode = enabled ? 1 : 0;
    rp_notify_local(s_rp.walkMode ? "RP Walk mode ON." : "RP Walk mode OFF.");
}

int jkRoleplay_IsLocalHolstered(void)
{
    return jkRoleplay_IsOn() && s_rp.holstered;
}

int jkRoleplay_IsHolstered(SithThing* pPlayer)
{
    if (pPlayer && pPlayer != rp_get_local_player()) return 0;
    return jkRoleplay_IsLocalHolstered();
}

void jkRoleplay_SetHolster(SithThing* pPlayer, int enabled)
{
    if (!jkRoleplay_IsOn() && enabled) return;
    if (!pPlayer) pPlayer = rp_get_local_player();
    if (!pPlayer || pPlayer != rp_get_local_player()) return;
    if (enabled && rp_is_in_duel(pPlayer)) return;

    int want = enabled ? 1 : 0;
    if (want == s_rp.holstered) return;

    if (want) {
        s_rp.savedRenderWeaponFlag = (pPlayer->flags & SITH_TF_RENDERWEAPON);
        s_rp.holstered = 1;
        jkSaber_Disable(pPlayer);
        pPlayer->flags &= ~SITH_TF_RENDERWEAPON;
        if (pPlayer->puppet) {
            sithPuppet_PlayMode(pPlayer, SITH_ANIM_HOLSTER, NULL);
            sithPuppet_SetArmedMode(pPlayer, 0);
        }
        if (s_rp.pose == JKRP_POSE_SIT) {
            rp_apply_sit_pose_track(pPlayer, 0);
        }
        rp_notify_local("Weapon holstered.");
    } else {
        s_rp.holstered = 0;
        pPlayer->flags = (pPlayer->flags & ~SITH_TF_RENDERWEAPON) | s_rp.savedRenderWeaponFlag;
        if (pPlayer->puppet) {
            int curWeap = sithInventory_GetCurrentWeapon(pPlayer);
            int armedMode = 0;
            if (curWeap == SITHBIN_LIGHTSABER || (Main_bMotsCompat && curWeap == SITHBIN_MOTS_LIGHTSABER)) {
                armedMode = 2;
            } else if (rp_is_seated_gun(pPlayer)) {
                armedMode = 1;
            }
            sithPuppet_SetArmedMode(pPlayer, armedMode);
        }
        sithWeapon_SyncPuppet(pPlayer);
        if (s_rp.pose == JKRP_POSE_SIT) {
            rp_apply_sit_pose_track(pPlayer, rp_is_seated_gun(pPlayer));
        }
        rp_notify_local("Weapon drawn.");
    }
}

int jkRoleplay_IsPeaceMode(void)
{
    return jkRoleplay_IsOn() && s_rp.peaceMode && (!sithNet_isMulti || sithNet_isServer);
}

void jkRoleplay_SetPeaceMode(int enabled)
{
    if (!jkRoleplay_IsOn() || (sithNet_isMulti && !sithNet_isServer)) return;
    s_rp.peaceMode = enabled ? 1 : 0;
    rp_notify(s_rp.peaceMode ? "RP Peace Mode ON (combat damage disabled)." : "RP Peace Mode OFF.", 0);
}

int jkRoleplay_ShouldBlockDamage(SithThing* pActor, SithThing* pAttackerOrWeapon)
{
    if (!jkRoleplay_IsPeaceMode() || !pActor) return 0;
    if (rp_is_in_duel(pActor)) return 0;
    if (pActor->type == SITH_THING_PLAYER) return 1;
    if (pAttackerOrWeapon) {
        SithThing* src = sithThing_GetThingParent(pAttackerOrWeapon);
        if (src && src->type == SITH_THING_PLAYER) {
            if (rp_is_in_duel(src)) return 0;
            return 1;
        }
    }
    return 0;
}

int jkRoleplay_IsOrbitCamActive(void)
{
    return jkRoleplay_IsOn() && s_rp.orbitCam;
}

int jkRoleplay_IsPhotoMode(void)
{
    return jkRoleplay_IsOn() && s_rp.photoMode;
}

int jkRoleplay_HandleOrbitZoom(int delta)
{
    if (!jkRoleplay_IsOn() || !s_rp.orbitCam) return 0;
    s_rp.orbitDist = stdMath_Clamp(s_rp.orbitDist - (flex_t)delta * 0.03f, 0.10f, 0.70f);
    return 1;
}

static void rp_set_orbit_cam(SithThing* pPlayer, int enabled)
{
    if (!pPlayer) pPlayer = rp_get_local_player();
    if (!pPlayer) return;

    int want = enabled ? 1 : 0;
    if (want == s_rp.orbitCam) return;

    if (want) {
        s_rp.orbitSavedCamIdx = rp_get_cur_cam_idx();
        rdVector3 bodyPYR;
        rdMatrix_ExtractAngles34(&pPlayer->orient, &bodyPYR);
        s_rp.orbitYaw = bodyPYR.y + 180.0f;
        s_rp.orbitPitch = 15.0f;
        s_rp.orbitDist = 0.26f;
        s_rp.orbitCam = 1;
        sithCamera_SetCameraFocus(&sithCamera_g_aCameras[1], pPlayer, NULL);
        sithCamera_SetCurrentCamera(&sithCamera_g_aCameras[1]);
        rp_notify_local("RP Orbit Camera ON (move mouse to orbit, +/- to zoom).");
    } else {
        s_rp.orbitCam = 0;
        if (!jkRoleplay_IsLockedPoseId(s_rp.pose) && s_rp.orbitSavedCamIdx >= 0 && s_rp.orbitSavedCamIdx < 2) {
            sithCamera_SetCurrentCamera(&sithCamera_g_aCameras[s_rp.orbitSavedCamIdx]);
        }
        rp_notify_local("RP Orbit Camera OFF.");
    }
}

static void rp_set_photo_mode(int enabled)
{
    int want = enabled ? 1 : 0;
    if (want == s_rp.photoMode) return;
    if (want) {
        s_rp.photoSavedNoHud = Main_bNoHUD;
        s_rp.photoMode = 1;
        Main_bNoHUD = 1;
        snprintf(s_rp.lastNotice, sizeof(s_rp.lastNotice), "RP Photo Mode ON (HUD hidden).");
    } else {
        s_rp.photoMode = 0;
        Main_bNoHUD = s_rp.photoSavedNoHud;
        rp_notify_local("RP Photo Mode OFF (HUD restored).");
    }
}

int jkRoleplay_UpdateOrbitCamera(SithCamera* pCamera, SithThing* pFocusThing)
{
    if (!jkRoleplay_IsOn() || !s_rp.orbitCam || !pCamera || !pFocusThing)
        return 0;
    if (pFocusThing != rp_get_local_player())
        return 0;

    rdVector3 pivot = pFocusThing->position;
    pivot.z += (s_rp.pose == JKRP_POSE_SLEEP) ? -0.05f : 0.035f;

    double yawRad = (double)s_rp.orbitYaw * (M_PI / 180.0);
    double pitchRad = (double)s_rp.orbitPitch * (M_PI / 180.0);
    double cp = cos(pitchRad);

    rdVector3 camPos;
    camPos.x = pivot.x + (flex_t)(-sin(yawRad) * cp * (double)s_rp.orbitDist);
    camPos.y = pivot.y + (flex_t)(cos(yawRad) * cp * (double)s_rp.orbitDist);
    camPos.z = pivot.z + (flex_t)(sin(pitchRad) * (double)s_rp.orbitDist);

    rdMatrix_LookAt(&pCamera->orient, &camPos, &pivot, 0.0f);
    pCamera->sector = sithCamera_SearchSectorInRadius(
        NULL,
        pFocusThing->sector,
        &pivot,
        &pCamera->orient.scale,
        0.02f,
        RAYCAST_2000 | RAYCAST_200
    );
    return 1;
}

int jkRoleplay_HandlePlayerControls(SithThing* pPlayer, flex_t deltaSecs)
{
    if (!jkRoleplay_IsOn() || !pPlayer || pPlayer != rp_get_local_player())
        return 0;

    /* Orbit camera mouse/turn control */
    if (s_rp.orbitCam) {
        flex_t turnAxis = sithControl_GetAxis(INPUT_FUNC_TURN);
        flex_t turnKey = sithControl_GetKeyAsAxis(INPUT_FUNC_TURN) * 120.0f * deltaSecs;
        flex_t pitchAxis = sithControl_GetAxis(INPUT_FUNC_PITCH);
        flex_t pitchKey = sithControl_GetKeyAsAxis(INPUT_FUNC_PITCH) * 90.0f * deltaSecs;

        s_rp.orbitYaw += turnAxis + turnKey;
        s_rp.orbitPitch = stdMath_Clamp(s_rp.orbitPitch - pitchAxis - pitchKey, -45.0f, 75.0f);
    }

    if (!jkRoleplay_IsLockedPoseId(s_rp.pose))
        return 0;

    /* Allow movement or jump keys after a short 250ms grace period to cleanly stand up */
    uint32_t elapsed = sithTime_g_msecGameTime - s_rp.poseStartMs;
    if (elapsed >= 250) {
        flex_t fwd = sithControl_GetKeyAsAxisNormalized(INPUT_FUNC_FORWARD);
        flex_t slide = sithControl_GetKeyAsAxisNormalized(INPUT_FUNC_SLIDE);
        int jumpRead = 0;
        sithControl_GetKey(INPUT_FUNC_JUMP, &jumpRead);
        if (fabsf(fwd) > 0.25f || fabsf(slide) > 0.25f || jumpRead != 0) {
            jkRoleplay_StandUp(pPlayer);
            return 0; /* let normal controls run next frame */
        }
    }

    /* Smooth ±90 deg seated upper-body swivel (when not in Orbit Camera mode) */
    if (!s_rp.orbitCam && (s_rp.pose == JKRP_POSE_SIT || s_rp.pose == JKRP_POSE_SITGROUND)) {
        flex_t turnAxis = sithControl_GetAxis(INPUT_FUNC_TURN);
        flex_t rotSpeed = (pPlayer->actorParams.maxRotVelocity > 1.0f) ? pPlayer->actorParams.maxRotVelocity : 150.0f;
        flex_t turnKey = sithControl_GetKeyAsAxis(INPUT_FUNC_TURN) * rotSpeed * deltaSecs;
        if (turnAxis != 0.0f || turnKey != 0.0f) {
            rdVector3 head = pPlayer->actorParams.headPYR;
            head.y = jkRoleplay_ClampSeatedHeadYaw((float)(head.y + turnAxis + turnKey));
            sithActor_SetHeadPYR(pPlayer, &head);
        } else if (sithControl_GetKey(INPUT_FUNC_CENTER, 0) && pPlayer->actorParams.headPYR.y != 0.0f) {
            rdVector3 head = pPlayer->actorParams.headPYR;
            flex_t step = deltaSecs * 180.0f;
            if (fabsf(head.y) <= step) {
                head.y = 0.0f;
            } else {
                head.y += (head.y > 0.0f) ? -step : step;
            }
            sithActor_SetHeadPYR(pPlayer, &head);
        }
    }

    /* Keep player stationary on seat/bed/floor while preserving head look & Activate */
    rdVector_Zero3(&pPlayer->physicsParams.acceleration);
    rdVector_Zero3(&pPlayer->physicsParams.vel);
    rdVector_Zero3(&pPlayer->physicsParams.angularVelocity);
    return 1;
}

/* =========================================================================
 * Time of Day Modulation (Real-Time Sector Lighting + Clean Reset)
 * ========================================================================= */

static void rp_free_time_snapshot(void)
{
    free(s_rp.sectorSnaps);
    s_rp.sectorSnaps = NULL;
    s_rp.numSectorSnaps = 0;

    free(s_rp.surfaceExtraSnaps);
    s_rp.surfaceExtraSnaps = NULL;
    s_rp.numSurfaceSnaps = 0;

    s_rp.timeWorld = NULL;
    s_rp.timeActive = 0;
    s_rp.timeHour = -1.0f;
}

static int rp_capture_time_snapshot(SithWorld* pWorld)
{
    if (!pWorld || !pWorld->aSectors || pWorld->numSectors <= 0)
        return 0;
    if (s_rp.timeWorld == pWorld && s_rp.sectorSnaps)
        return 1;

    rp_free_time_snapshot();

    s_rp.sectorSnaps = (jkRpSectorLightSnap*)calloc((size_t)pWorld->numSectors, sizeof(jkRpSectorLightSnap));
    if (!s_rp.sectorSnaps) return 0;

    for (int i = 0; i < pWorld->numSectors; ++i) {
        s_rp.sectorSnaps[i].ambientLight = pWorld->aSectors[i].ambientLight;
        s_rp.sectorSnaps[i].extraLight = pWorld->aSectors[i].extraLight;
        s_rp.sectorSnaps[i].tint = pWorld->aSectors[i].tint;
    }
    s_rp.numSectorSnaps = pWorld->numSectors;

    if (pWorld->surfaces && pWorld->numSurfaces > 0) {
        s_rp.surfaceExtraSnaps = (flex_t*)calloc((size_t)pWorld->numSurfaces, sizeof(flex_t));
        if (s_rp.surfaceExtraSnaps) {
            for (int i = 0; i < pWorld->numSurfaces; ++i) {
                s_rp.surfaceExtraSnaps[i] = pWorld->surfaces[i].surfaceInfo.face.extraLight;
            }
            s_rp.numSurfaceSnaps = pWorld->numSurfaces;
        }
    }

    s_rp.timeWorld = pWorld;
    return 1;
}

static int rp_apply_time_preset(const jkRpTimePreset* preset)
{
    if (!preset || !preset->valid) return 0;
    SithWorld* pWorld = sithWorld_g_pCurrentWorld;
    if (!pWorld || !pWorld->aSectors) return 0;

    if (preset->isReset) {
        if (s_rp.timeWorld == pWorld && s_rp.sectorSnaps) {
            int nSec = (s_rp.numSectorSnaps < pWorld->numSectors) ? s_rp.numSectorSnaps : pWorld->numSectors;
            for (int i = 0; i < nSec; ++i) {
                pWorld->aSectors[i].ambientLight = s_rp.sectorSnaps[i].ambientLight;
                pWorld->aSectors[i].extraLight = s_rp.sectorSnaps[i].extraLight;
                pWorld->aSectors[i].tint = s_rp.sectorSnaps[i].tint;
            }
            if (s_rp.surfaceExtraSnaps && pWorld->surfaces) {
                int nSurf = (s_rp.numSurfaceSnaps < pWorld->numSurfaces) ? s_rp.numSurfaceSnaps : pWorld->numSurfaces;
                for (int i = 0; i < nSurf; ++i) {
                    pWorld->surfaces[i].surfaceInfo.face.extraLight = s_rp.surfaceExtraSnaps[i];
                }
            }
        }
        s_rp.timeActive = 0;
        s_rp.timeHour = -1.0f;
        rp_notify_local("Time of day reset to map default.");
        return 1;
    }

    if (!rp_capture_time_snapshot(pWorld))
        return 0;

    int nSec = (s_rp.numSectorSnaps < pWorld->numSectors) ? s_rp.numSectorSnaps : pWorld->numSectors;
    for (int i = 0; i < nSec; ++i) {
        SithSector* sec = &pWorld->aSectors[i];
        const jkRpSectorLightSnap* orig = &s_rp.sectorSnaps[i];

        /* Detect outdoor sky sectors so Drazen Isle outdoor streets darken dramatically at night
         * while cozy interiors keep warmer ambient light! */
        int isOutdoor = 0;
        for (uint32_t s = 0; s < sec->numSurfaces; ++s) {
            if (sec->surfaces[s].flags & (SITH_SURFACE_CEILING_SKY | SITH_SURFACE_HORIZON_SKY)) {
                isOutdoor = 1;
                break;
            }
        }

        flex_t scale = isOutdoor ? preset->ambientScale : (0.5f + 0.5f * preset->ambientScale);
        flex_t amb = orig->ambientLight * scale;
        if (amb < preset->ambientFloor && orig->ambientLight > preset->ambientFloor)
            amb = preset->ambientFloor;
        sec->ambientLight = stdMath_Clamp(amb, 0.0f, 1.0f);
        sec->extraLight = orig->extraLight * scale;

        /* Blend tint only on non-underwater sectors so underwater blue tint stays intact */
        if (!(sec->flags & SITH_SECTOR_UNDERWATER)) {
            flex_t tintScale = isOutdoor ? 1.0f : 0.45f;
            sec->tint.x = stdMath_Clamp(orig->tint.x + preset->tintR * tintScale, 0.0f, 1.0f);
            sec->tint.y = stdMath_Clamp(orig->tint.y + preset->tintG * tintScale, 0.0f, 1.0f);
            sec->tint.z = stdMath_Clamp(orig->tint.z + preset->tintB * tintScale, 0.0f, 1.0f);
        }
    }

    if (s_rp.surfaceExtraSnaps && pWorld->surfaces) {
        int nSurf = (s_rp.numSurfaceSnaps < pWorld->numSurfaces) ? s_rp.numSurfaceSnaps : pWorld->numSurfaces;
        for (int i = 0; i < nSurf; ++i) {
            SithSurface* surf = &pWorld->surfaces[i];
            if (surf->flags & (SITH_SURFACE_CEILING_SKY | SITH_SURFACE_HORIZON_SKY)) {
                surf->surfaceInfo.face.extraLight = s_rp.surfaceExtraSnaps[i] + preset->surfaceExtraDelta * 1.15f;
            } else {
                surf->surfaceInfo.face.extraLight = s_rp.surfaceExtraSnaps[i] + preset->surfaceExtraDelta * 0.75f;
            }
        }
    }

    s_rp.timeActive = 1;
    s_rp.timeHour = preset->hour;

    char msg[128];
    snprintf(msg, sizeof(msg), "Time of day set to %s (%.1fh).", preset->label ? preset->label : "Custom", preset->hour);
    rp_notify_local(msg);
    return 1;
}

int jkRoleplay_SetTimeOfDayFloat(float hour)
{
    if (!jkRoleplay_IsOn()) return 0;
    jkRpTimePreset preset;
    if (hour < 0.0f) {
        memset(&preset, 0, sizeof(preset));
        preset.valid = 1;
        preset.isReset = 1;
        preset.hour = -1.0f;
        preset.label = "Default";
    } else {
        jkRoleplay_EvalTimeOfDay(hour, &preset);
    }
    return rp_apply_time_preset(&preset);
}

/* =========================================================================
 * Door Lock / Unlock / Knock
 * ========================================================================= */

static int rp_is_real_path_door(const SithThing* t)
{
    if (!t || t->type == SITH_THING_FREE || t->moveType != SITH_MT_PATH)
        return 0;
    return (t->trackParams.loadedFrames > 0 || t->trackParams.sizeFrames > 0);
}

static SithThing* rp_find_nearby_door(SithThing* pPlayer)
{
    if (!pPlayer || !sithWorld_g_pCurrentWorld || !sithWorld_g_pCurrentWorld->aThings)
        return NULL;

    /* 1. Raycast directly ahead (0.35 JKU) */
    rdMatrix34 lookMat = pPlayer->orient;
    rdVector3 eyePos = pPlayer->position;
    rdMatrix_PreRotate34(&lookMat, &pPlayer->actorParams.headPYR);
    rdVector_Add3Acc(&eyePos, &pPlayer->actorParams.eyeOffset);
    SithSector* eyeSec = sithCollision_FindSectorInRadius(pPlayer->sector, &pPlayer->position, &eyePos, 0.0f);
    if (eyeSec) {
        SithThing* hitDoor = NULL;
        sithCollision_SearchForCollisions(eyeSec, pPlayer, &eyePos, &lookMat.lvec, 0.35f, 0.03f, RAYCAST_2);
        for (SithCollision* res = sithCollision_PopStack(); res; res = sithCollision_PopStack()) {
            if ((res->type & SITHCOLLISION_THING) && rp_is_real_path_door(res->pThingCollided)) {
                hitDoor = res->pThingCollided;
                break;
            }
            if (res->type & SITHCOLLISION_WORLD) break;
        }
        sithCollision_DecreaseStackLevel();
        if (hitDoor) return hitDoor;
    }

    /* 2. Fallback: nearest animated SITH_MT_PATH door thing within 0.30 JKU */
    SithThing* best = NULL;
    flex_t bestDistSq = 0.30f * 0.30f;
    for (int i = 0; i < sithWorld_g_pCurrentWorld->numThingsLoaded; ++i) {
        SithThing* t = &sithWorld_g_pCurrentWorld->aThings[i];
        if (!rp_is_real_path_door(t)) continue;
        rdVector3 d;
        rdVector_Sub3(&d, &t->position, &pPlayer->position);
        flex_t d2 = d.x * d.x + d.y * d.y + d.z * d.z;
        if (d2 < bestDistSq) {
            bestDistSq = d2;
            best = t;
        }
    }
    return best;
}

static void rp_cmd_door_lock(int lockState)
{
    if (sithNet_isMulti && !sithNet_isServer) {
        rp_notify_local("Only the room host can lock or unlock doors in multiplayer.");
        return;
    }
    SithThing* pPlayer = rp_get_local_player();
    if (!pPlayer) return;
    SithThing* door = rp_find_nearby_door(pPlayer);
    if (!door) {
        rp_notify_local("No door nearby to lock or unlock.");
        return;
    }
    char nameBuf[96];
    rp_get_display_name(nameBuf, sizeof(nameBuf));
    jkRoleplay_LockTableSetLocked(&s_rp.doorLocks, (int)door->idx, door->signature, lockState, nameBuf);
    rp_notify_local(lockState ? "Door locked." : "Door unlocked.");
}

static void rp_cmd_door_knock(void)
{
    SithThing* pPlayer = rp_get_local_player();
    if (!pPlayer) return;
    char nameBuf[96], msg[256];
    rp_get_display_name(nameBuf, sizeof(nameBuf));
    snprintf(msg, sizeof(msg), "* %s knocks on the door. *", nameBuf);
    sithConsole_AlertSound();
    rp_notify(msg, 1);
}

/* =========================================================================
 * Live Skin / Model Switcher (/skin [name|next|list])
 * ========================================================================= */

static void rp_load_skins_list(void)
{
    if (s_rp.skinsLoaded) return;
    s_rp.skinsLoaded = 1;
    s_rp.numSkins = 0;

    if (stdConffile_Open("misc\\models.dat")) {
        int declared = 0;
        if (stdConffile_ReadLine() && sscanf(stdConffile_g_aLine, "nummodels: %d", &declared) == 1) {
            while (stdConffile_ReadLine() && s_rp.numSkins < JKRP_MAX_SKINS) {
                int idx = 0;
                char mname[64], sname[64];
                if (sscanf(stdConffile_g_aLine, "%d: %31s %63s", &idx, mname, sname) == 3) {
                    snprintf(s_rp.skinModels[s_rp.numSkins], sizeof(s_rp.skinModels[0]), "%.31s", mname);
                    ++s_rp.numSkins;
                }
            }
        }
        stdConffile_Close();
    }

    if (s_rp.numSkins == 0) {
        /* Fallback defaults */
        static const char* const kDefaults[] = { "ky.3do", "kyj1.3do", "kyb1.3do", "kys0.3do", "kym0.3do" };
        for (size_t i = 0; i < sizeof(kDefaults) / sizeof(kDefaults[0]); ++i) {
            snprintf(s_rp.skinModels[s_rp.numSkins++], sizeof(s_rp.skinModels[0]), "%s", kDefaults[i]);
        }
    }
}

static void rp_cmd_skin(const char* arg)
{
    SithThing* pPlayer = rp_get_local_player();
    if (!pPlayer || rp_is_in_duel(pPlayer)) return;
    rp_load_skins_list();

    if (arg && !__strcmpi(arg, "list")) {
        char buf[256];
        size_t pos = (size_t)snprintf(buf, sizeof(buf), "Skins (%d): ", s_rp.numSkins);
        int limit = (s_rp.numSkins < 12) ? s_rp.numSkins : 12;
        for (int i = 0; i < limit && pos + 16 < sizeof(buf); ++i) {
            pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos, "%s%s", (i == 0) ? "" : ", ", s_rp.skinModels[i]);
        }
        rp_notify_local(buf);
        return;
    }

    char modelName[64];
    if (!arg || !*arg || !__strcmpi(arg, "next")) {
        s_rp.curSkinIdx = (s_rp.curSkinIdx + 1) % s_rp.numSkins;
        snprintf(modelName, sizeof(modelName), "%s", s_rp.skinModels[s_rp.curSkinIdx]);
    } else {
        if (jkRoleplay_StrContainsCaseInsensitive(arg, ".3do")) {
            snprintf(modelName, sizeof(modelName), "%.59s", arg);
        } else {
            snprintf(modelName, sizeof(modelName), "%.55s.3do", arg);
        }
    }

    SithWorld* prevLast = sithWorld_g_pLastLoadedWorld;
    if (sithWorld_g_pCurrentWorld)
        sithWorld_g_pLastLoadedWorld = sithWorld_g_pCurrentWorld;
    rdModel3* pModel = sithModel_Load(modelName, 1);
    sithWorld_g_pLastLoadedWorld = prevLast;

    if (!pModel) {
        char msg[128];
        snprintf(msg, sizeof(msg), "Skin model '%s' not found.", modelName);
        rp_notify_local(msg);
        return;
    }

    sithThing_SetThingModel(pPlayer, pModel);
    if (sithNet_isMulti) {
        sithDSSThing_SetModel(pPlayer, -1);
    }

    char msg[128];
    snprintf(msg, sizeof(msg), "Changed skin to %s.", pModel->filename);
    rp_notify_local(msg);
}

/* =========================================================================
 * Prop Spawner (/spawnprop & /delprop)
 * ========================================================================= */

static SithThing* rp_find_prop_template(const char* name)
{
    if (!name || !*name) return NULL;

    /* 1. Direct template lookup */
    SithThing* direct = sithTemplate_GetTemplate(name);
    if (direct) return direct;

    /* 2. Friendly category -> common loaded templates across JK & RP maps */
    static const char* const kChairCands[]   = { "chair3", "minichair3", "chair04", "chair2", "chair", "boatchair", "chair07" };
    static const char* const kSofaCands[]    = { "sofa", "couch" };
    static const char* const kBedCands[]     = { "bed" };
    static const char* const kStoolCands[]   = { "barstool", "chair04" };
    static const char* const kBenchCands[]   = { "bench", "sofa", "couch" };
    static const char* const kTableCands[]   = { "table", "table2", "bartable", "desk" };

    const char* const* list = NULL;
    size_t count = 0;

    if (!__strcmpi(name, "chair"))         { list = kChairCands; count = sizeof(kChairCands) / sizeof(kChairCands[0]); }
    else if (!__strcmpi(name, "sofa") || !__strcmpi(name, "couch"))
                                          { list = kSofaCands;  count = sizeof(kSofaCands) / sizeof(kSofaCands[0]); }
    else if (!__strcmpi(name, "bed"))      { list = kBedCands;   count = sizeof(kBedCands) / sizeof(kBedCands[0]); }
    else if (!__strcmpi(name, "barstool") || !__strcmpi(name, "stool"))
                                          { list = kStoolCands; count = sizeof(kStoolCands) / sizeof(kStoolCands[0]); }
    else if (!__strcmpi(name, "bench"))    { list = kBenchCands; count = sizeof(kBenchCands) / sizeof(kBenchCands[0]); }
    else if (!__strcmpi(name, "table"))    { list = kTableCands; count = sizeof(kTableCands) / sizeof(kTableCands[0]); }

    for (size_t i = 0; i < count; ++i) {
        SithThing* t = sithTemplate_GetTemplate(list[i]);
        if (t) return t;
    }
    return NULL;
}

static void rp_cmd_spawnprop(const char* arg)
{
    if (sithNet_isMulti && !sithNet_isServer) {
        rp_notify_local("Only the room host can spawn props in multiplayer.");
        return;
    }
    SithThing* pPlayer = rp_get_local_player();
    if (!pPlayer || rp_is_in_duel(pPlayer)) return;

    if (!arg || !*arg || !__strcmpi(arg, "list")) {
        rp_notify_local("Props: chair, sofa, bed, barstool, bench, table (or any loaded template).");
        return;
    }

    SithThing* tmpl = rp_find_prop_template(arg);
    if (!tmpl) {
        char msg[128];
        snprintf(msg, sizeof(msg), "No loaded prop template found for '%.48s' in this map.", arg);
        rp_notify_local(msg);
        return;
    }

    /* Spawn 0.18 JKU in front of player at floor level */
    rdVector3 spawnPos = pPlayer->position;
    rdVector_ScaleAdd3Acc(&spawnPos, &pPlayer->orient.lvec, 0.18f);
    spawnPos.z = rp_player_floor_z(pPlayer) + 0.05f;

    SithSector* destSec = sithCollision_FindSectorInRadius(pPlayer->sector, &pPlayer->position, &spawnPos, 0.0f);
    if (!destSec) destSec = pPlayer->sector;

    rdMatrix34 spawnOri;
    rp_build_upright_orient(&spawnOri, pPlayer->orient.lvec.x, pPlayer->orient.lvec.y);

    SithThing* spawned = sithThing_CreateThingAtPos(tmpl, &spawnPos, &spawnOri, destSec, NULL);
    if (!spawned) {
        rp_notify_local("Failed to spawn prop.");
        return;
    }

    if (s_rp.numSpawnedProps >= JKRP_MAX_SPAWNED_PROPS) {
        memmove(&s_rp.spawnedProps[0], &s_rp.spawnedProps[1], sizeof(s_rp.spawnedProps[0]) * (JKRP_MAX_SPAWNED_PROPS - 1));
        s_rp.numSpawnedProps = JKRP_MAX_SPAWNED_PROPS - 1;
    }
    jkRpSpawnedPropRef* slot = &s_rp.spawnedProps[s_rp.numSpawnedProps++];
    slot->inUse = 1;
    slot->thingIdx = (int)spawned->idx;
    slot->signature = spawned->signature;
    snprintf(slot->name, sizeof(slot->name), "%.31s", arg);

    char msg[128];
    snprintf(msg, sizeof(msg), "Spawned prop '%.31s' (thing #%u).", arg, spawned->idx);
    rp_notify_local(msg);
}

static void rp_cmd_delprop(void)
{
    if (sithNet_isMulti && !sithNet_isServer) {
        rp_notify_local("Only the room host can delete spawned props in multiplayer.");
        return;
    }
    while (s_rp.numSpawnedProps > 0) {
        jkRpSpawnedPropRef* top = &s_rp.spawnedProps[--s_rp.numSpawnedProps];
        if (!top->inUse) continue;
        SithThing* t = rp_validate_thing_ref(top->thingIdx, top->signature);
        top->inUse = 0;
        if (t) {
            sithThing_DestroyThing(t);
            char msg[128];
            snprintf(msg, sizeof(msg), "Deleted prop '%s'.", top->name);
            rp_notify_local(msg);
            return;
        }
    }
    rp_notify_local("No spawned RP props to delete.");
}

/* =========================================================================
 * Credits & Economy (Per-Player Wallets for MP Safety)
 * ========================================================================= */

static void rp_ensure_player_wallets(void)
{
    if (s_rp.playerCreditsInitted) return;
    s_rp.playerCreditsInitted = 1;
    for (int i = 0; i < JKPLAYER_NUM_INFOS; ++i) {
        jkRoleplay_CreditsInit(&s_rp.playerCredits[i], 100);
    }
    jkRoleplay_CreditsInit(&s_rp.credits, s_cvarCredits);
}

static jkRpCreditAccount* rp_get_wallet_for_player(SithThing* pPlayer, int* outIsLocal)
{
    rp_ensure_player_wallets();
    SithThing* local = rp_get_local_player();
    if (!pPlayer || pPlayer == local) {
        if (outIsLocal) *outIsLocal = 1;
        return &s_rp.credits;
    }
    int slot = sithPlayer_GetThingPlayerNum(pPlayer);
    if (slot >= 0 && slot < JKPLAYER_NUM_INFOS) {
        if (outIsLocal) *outIsLocal = 0;
        return &s_rp.playerCredits[slot];
    }
    if (outIsLocal) *outIsLocal = 0;
    return NULL;
}

int jkRoleplay_GetCredits(SithThing* pPlayer)
{
    int isLocal = 0;
    jkRpCreditAccount* wallet = rp_get_wallet_for_player(pPlayer, &isLocal);
    return wallet ? wallet->balance : 0;
}

int jkRoleplay_AddCredits(SithThing* pPlayer, int delta)
{
    if (!jkRoleplay_IsOn()) return jkRoleplay_GetCredits(pPlayer);
    int isLocal = 0;
    jkRpCreditAccount* wallet = rp_get_wallet_for_player(pPlayer, &isLocal);
    if (!wallet) return 0;
    int bal = jkRoleplay_CreditsAdd(wallet, delta);
    if (isLocal) {
        s_cvarCredits = bal;
        sithCvar_SetInt("rp_credits", bal);
    }
    return bal;
}

static void rp_cmd_whisper(const char* args, const char* displayName)
{
    const char* colon = strchr(args, ':');
    if (!colon || colon == args || colon - args > 31) {
        rp_notify_local("Usage: /w <player name>: <message>");
        return;
    }
    const char* text = colon + 1;
    while (isspace((unsigned char)*text)) ++text;
    if (!*text) {
        rp_notify_local("Enter a message after the player's name.");
        return;
    }
    char name[32];
    memcpy(name, args, (size_t)(colon - args));
    name[colon - args] = 0;
    char16_t wideName[32];
    stdString_CharToWchar(wideName, name, 32);

    SithPlayer* target = NULL;
    for (uint32_t i = 0; i < jkPlayer_maxPlayers && i < JKPLAYER_NUM_INFOS; ++i) {
        SithPlayer* player = &jkPlayer_playerInfos[i];
        if (!(player->flags & 1) || __wcsicmp(player->player_name, wideName)) continue;
        if (target) {
            rp_notify_local("Multiple players have that name. Whisper was not sent.");
            return;
        }
        target = player;
    }
    if (!target || target == sithPlayer_g_pLocalPlayer || !target->playerNetId ||
        target->playerNetId == UINT32_MAX) {
        rp_notify_local("Choose another connected player by their in-game name.");
        return;
    }

    char line[128]; /* DSS_CHAT includes the terminating byte in its 128-byte limit. */
    if (snprintf(line, sizeof(line), "[Whisper] %s: %s", displayName, text) >= (int)sizeof(line)) {
        rp_notify_local("Whisper is too long. Shorten the message and try again.");
        return;
    }
    sithMulti_SendChatTo(line, -1, -1, target->playerNetId);
    rp_notify_local(line);
}

/* =========================================================================
 * Default RP Keybinds & Help
 * ========================================================================= */

static void rp_apply_default_binds(void)
{
    /* All 9 keys are unbound by default in retail JK/MotS and JKWeb (leaving K free for Duels,
     * X for Jump, Z for Fire2, V for MLook, and WASD/Q/E/R/F/G/T/C untouched). */
    sithCommand_AddBind('n', "rp_sit");
    sithCommand_AddBind('b', "rp_sleep");
    sithCommand_AddBind('m', "rp_walk");
    sithCommand_AddBind('h', "rp_holster");
    sithCommand_AddBind('p', "rp_cam");
    sithCommand_AddBind('j', "rp_emote bow");
    sithCommand_AddBind('i', "rp_emote meditate");
    sithCommand_AddBind('l', "rp_emote dance");
    sithCommand_AddBind('u', "rp_emote wave");
    rp_notify_local("RP binds set: N=sit B=sleep M=walk H=holster P=cam J=bow I=meditate L=dance U=wave");
}

static void rp_print_help(void)
{
    rp_notify_local("RP Poses: /sit /sitground /sleep /stand /bow /wave /salute /drink /smoke /cheer /clap /dance /meditate /kneel /lean /surrender");
    rp_notify_local("RP Chat/Utility: /me /ooc /say /w /shout /pa /roll [NdM] /rpname /rptitle /walk /holster /peace /cam /photo /lock /unlock /knock /skin /credits /pay /time /spawnprop /delprop /rpbinds");
}

/* =========================================================================
 * Unified Slash & Console Command Dispatcher
 * ========================================================================= */

static int rp_execute_parsed(const jkRpSlashParsed* p)
{
    if (!p) return 0;
    SithThing* pPlayer = rp_get_local_player();

    char nameBuf[96];
    char msg[512];
    rp_get_display_name(nameBuf, sizeof(nameBuf));

    switch (p->cmdId) {
        case JKRP_CMD_SIT:
            if (!pPlayer) return 1;
            if (s_rp.pose == JKRP_POSE_SIT || s_rp.pose == JKRP_POSE_SITGROUND) {
                jkRoleplay_StandUp(pPlayer);
                return 1;
            }
            /* Try nearby chair/sofa/bench/ledge first, fall back to sitting cross-legged on ground! */
            {
                jkRpProbeResult probe;
                rp_probe_look_target(pPlayer, &probe);
                if (probe.found && !probe.isLedge && probe.pThing && probe.furnClass != JKRP_FURN_BED) {
                    jkRoleplay_SitOnThing(pPlayer, probe.pThing, &probe.hitPos);
                    return 1;
                }
                if (probe.found && probe.isLedge) {
                    rp_sit_on_ledge(pPlayer, &probe.hitPos, &pPlayer->position);
                    return 1;
                }
            }
            rp_enter_floor_pose(pPlayer, jkRoleplay_GetEmoteSpec(JKRP_EMOTE_SITGROUND), 1, 0);
            return 1;

        case JKRP_CMD_SITGROUND:
            if (!pPlayer) return 1;
            if (s_rp.pose == JKRP_POSE_SITGROUND) jkRoleplay_StandUp(pPlayer);
            else rp_enter_floor_pose(pPlayer, jkRoleplay_GetEmoteSpec(JKRP_EMOTE_SITGROUND), 1, 0);
            return 1;

        case JKRP_CMD_SLEEP:
            if (!pPlayer) return 1;
            if (s_rp.pose == JKRP_POSE_SLEEP) {
                jkRoleplay_StandUp(pPlayer);
                return 1;
            }
            {
                jkRpProbeResult probe;
                rp_probe_look_target(pPlayer, &probe);
                if (probe.found && !probe.isLedge && probe.pThing && probe.furnClass == JKRP_FURN_BED) {
                    jkRoleplay_SitOnThing(pPlayer, probe.pThing, &probe.hitPos);
                    return 1;
                }
            }
            rp_enter_floor_pose(pPlayer, jkRoleplay_GetEmoteSpec(JKRP_EMOTE_SLEEP), 1, 0);
            return 1;

        case JKRP_CMD_STAND:
            if (pPlayer) {
                if (!jkRoleplay_StandUp(pPlayer))
                    rp_notify_local("Already standing.");
            }
            return 1;

        case JKRP_CMD_EMOTE:
            if (!pPlayer) return 1;
            {
                const jkRpEmoteSpec* spec = NULL;
                if (p->shortcutEmote != JKRP_EMOTE_NONE) {
                    spec = jkRoleplay_GetEmoteSpec(p->shortcutEmote);
                } else if (p->args[0]) {
                    spec = jkRoleplay_FindEmoteByName(p->args);
                }
                if (!spec) {
                    rp_notify_local("Emotes: bow, wave, salute, drink, smoke, cheer, clap, dance, meditate, kneel, lean, surrender, sitground, sit, sleep");
                    return 1;
                }
                if (spec->isLockedPose && s_rp.pose == (int)spec->poseId) {
                    jkRoleplay_StandUp(pPlayer);
                } else {
                    jkRoleplay_PlayEmote(pPlayer, spec->emoteId);
                }
            }
            return 1;

        case JKRP_CMD_ME:
            if (!p->args[0]) { rp_notify_local("Usage: /me <action>"); return 1; }
            snprintf(msg, sizeof(msg), "* %s %s *", nameBuf, p->args);
            rp_notify(msg, 1);
            return 1;

        case JKRP_CMD_OOC:
            if (!p->args[0]) { rp_notify_local("Usage: /ooc <text>"); return 1; }
            snprintf(msg, sizeof(msg), "[OOC] %s: %s", nameBuf, p->args);
            rp_notify(msg, 1);
            return 1;

        case JKRP_CMD_SAY:
            if (!p->args[0]) { rp_notify_local("Usage: /say <text>"); return 1; }
            snprintf(msg, sizeof(msg), "%s says: \"%s\"", nameBuf, p->args);
            rp_notify(msg, 1);
            return 1;

        case JKRP_CMD_WHISPER:
            if (!sithNet_isMulti || !pPlayer) {
                rp_notify_local("Join a multiplayer game to send a whisper.");
                return 1;
            }
            rp_cmd_whisper(p->args, nameBuf);
            return 1;

        case JKRP_CMD_SHOUT:
            if (!p->args[0]) { rp_notify_local("Usage: /shout <text>"); return 1; }
            snprintf(msg, sizeof(msg), "[Shout] %s shouts: \"%s\"", nameBuf, p->args);
            rp_notify(msg, 1);
            return 1;

        case JKRP_CMD_PA:
            if (!p->args[0]) { rp_notify_local("Usage: /pa <announcement>"); return 1; }
            snprintf(msg, sizeof(msg), "[PA] %s: %s", nameBuf, p->args);
            sithConsole_AlertSound();
            rp_notify(msg, 1);
            return 1;

        case JKRP_CMD_ROLL:
            {
                jkRpDiceResult res;
                if (!jkRoleplay_RollDice(p->args, NULL, NULL, &res)) {
                    rp_notify_local("Usage: /roll [NdM] (e.g. /roll, /roll 100, /roll 2d6)");
                    return 1;
                }
                jkRoleplay_FormatDiceResult(nameBuf, &res, msg, sizeof(msg));
                rp_notify(msg, 1);
            }
            return 1;

        case JKRP_CMD_RPNAME:
            if (!p->args[0]) {
                snprintf(msg, sizeof(msg), "RP Name: %.63s", s_cvarRpName[0] ? s_cvarRpName : "Kyle");
                rp_notify_local(msg);
                return 1;
            }
            sithCvar_SetStr("rp_name", p->args);
            snprintf(msg, sizeof(msg), "RP Name set to: %.63s", s_cvarRpName[0] ? s_cvarRpName : p->args);
            rp_notify_local(msg);
            return 1;

        case JKRP_CMD_RPTITLE:
            if (!p->args[0] || !__strcmpi(p->args, "clear") || !__strcmpi(p->args, "none")) {
                sithCvar_SetStr("rp_title", "");
                rp_notify_local("RP Title cleared.");
                return 1;
            }
            sithCvar_SetStr("rp_title", p->args);
            snprintf(msg, sizeof(msg), "RP Title set to: [%.63s]", s_cvarRpTitle[0] ? s_cvarRpTitle : p->args);
            rp_notify_local(msg);
            return 1;

        case JKRP_CMD_WALK:
            jkRoleplay_SetWalking(pPlayer, !s_rp.walkMode);
            return 1;

        case JKRP_CMD_HOLSTER:
            jkRoleplay_SetHolster(pPlayer, !s_rp.holstered);
            return 1;

        case JKRP_CMD_PEACE:
            if (sithNet_isMulti && !sithNet_isServer) {
                rp_notify_local("Only the room host can toggle /peace in multiplayer.");
                return 1;
            }
            if (p->args[0]) {
                int en = (!__strcmpi(p->args, "1") || !__strcmpi(p->args, "on") || !__strcmpi(p->args, "true"));
                jkRoleplay_SetPeaceMode(en);
            } else {
                jkRoleplay_SetPeaceMode(!s_rp.peaceMode);
            }
            return 1;

        case JKRP_CMD_CAM:
            rp_set_orbit_cam(pPlayer, !s_rp.orbitCam);
            return 1;

        case JKRP_CMD_PHOTO:
            rp_set_photo_mode(!s_rp.photoMode);
            return 1;

        case JKRP_CMD_LOCK:
            rp_cmd_door_lock(1);
            return 1;

        case JKRP_CMD_UNLOCK:
            rp_cmd_door_lock(0);
            return 1;

        case JKRP_CMD_KNOCK:
            rp_cmd_door_knock();
            return 1;

        case JKRP_CMD_SKIN:
            rp_cmd_skin(p->args);
            return 1;

        case JKRP_CMD_CREDITS:
            snprintf(msg, sizeof(msg), "Credits: %d cr", s_rp.credits.balance);
            rp_notify_local(msg);
            return 1;

        case JKRP_CMD_PAY:
            rp_notify_local("Player-to-player credit transfers are unavailable. Your balance has not changed.");
            return 1;

        case JKRP_CMD_GIVECREDITS:
            if (!p->args[0]) {
                rp_notify_local("Usage: /givecredits <amount>");
                return 1;
            }
            {
                int delta = atoi(p->args);
                int bal = jkRoleplay_AddCredits(pPlayer, delta);
                snprintf(msg, sizeof(msg), "Credits updated (%+d cr). Balance: %d cr.", delta, bal);
                rp_notify_local(msg);
            }
            return 1;

        case JKRP_CMD_TIME:
            if (!p->args[0]) {
                if (s_rp.timeActive) {
                    snprintf(msg, sizeof(msg), "Current RP time: %.1fh (use /time dawn|day|dusk|night|reset|0..24)", s_rp.timeHour);
                } else {
                    snprintf(msg, sizeof(msg), "Time of day: map default (use /time dawn|day|dusk|night|reset|0..24)");
                }
                rp_notify_local(msg);
                return 1;
            }
            {
                jkRpTimePreset preset;
                if (!jkRoleplay_ParseTimeOfDay(p->args, &preset)) {
                    rp_notify_local("Usage: /time <dawn|day|dusk|night|reset|0..24>");
                    return 1;
                }
                rp_apply_time_preset(&preset);
            }
            return 1;

        case JKRP_CMD_SPAWNPROP:
            rp_cmd_spawnprop(p->args);
            return 1;

        case JKRP_CMD_DELPROP:
            rp_cmd_delprop();
            return 1;

        case JKRP_CMD_RPBINDS:
            rp_apply_default_binds();
            return 1;

        case JKRP_CMD_RPHELP:
            rp_print_help();
            return 1;

        case JKRP_CMD_UNKNOWN:
        default:
            snprintf(msg, sizeof(msg), "Unknown RP command '/%s'. Type /rphelp for a list.", p->verb);
            rp_notify_local(msg);
            return 1;
    }
}

int jkRoleplay_TrySlashChat(const char* pText)
{
    if (!pText) return 0;
    while (*pText && isspace((unsigned char)*pText)) ++pText;
    if (*pText != '/') return 0;

    jkRpSlashParsed parsed;
    if (!jkRoleplay_ParseSlashCommand(pText, &parsed))
        return 0;
    if (!jkRoleplay_IsOn()
#ifdef PLATFORM_WSRELAY
        || stdComm_WSRelay_bViewer
#endif
    ) {
        // A private command must never fall through to the ordinary room chat.
        if (parsed.cmdId == JKRP_CMD_WHISPER) {
            rp_notify_local("Whisper was not sent: roleplay is off in this game.");
            return 1;
        }
#ifdef PLATFORM_WSRELAY
        if (stdComm_WSRelay_bViewer)
            return 0;
#endif
        // Any other /line goes on as before.
        if (parsed.cmdId == JKRP_CMD_UNKNOWN)
            return 0;
        // Added (jkweb): roleplay is the host's choice (jkRoleplay_IsOn), so a
        // roleplay command where it's off says why, to this player only.
        rp_notify_local("Roleplay is off here. The host can turn it on in Host > Advanced.");
        return 1;
    }
    return rp_execute_parsed(&parsed);
}

int jkRoleplay_ExecCommand(const char* pCmdLine)
{
    if (!pCmdLine) return 0;
    while (*pCmdLine && isspace((unsigned char)*pCmdLine)) ++pCmdLine;
    if (!*pCmdLine) return 0;

    if (*pCmdLine == '/') {
        return jkRoleplay_TrySlashChat(pCmdLine);
    }

    /* Accept console form "rp_<cmd> [args]" by translating to "/<cmd> [args]" */
    if (!strncmp(pCmdLine, "rp_", 3) || !strncmp(pCmdLine, "RP_", 3)) {
        char buf[300];
        const char* rest = pCmdLine + 3;
        /* Normalize rp_name -> /rpname, rp_title -> /rptitle, rp_binds -> /rpbinds, rp_help -> /rphelp */
        if (!strncmp(rest, "name", 4) && (rest[4] == '\0' || isspace((unsigned char)rest[4]))) {
            snprintf(buf, sizeof(buf), "/rpname%s", rest + 4);
        } else if (!strncmp(rest, "title", 5) && (rest[5] == '\0' || isspace((unsigned char)rest[5]))) {
            snprintf(buf, sizeof(buf), "/rptitle%s", rest + 5);
        } else if (!strncmp(rest, "binds", 5) && (rest[5] == '\0' || isspace((unsigned char)rest[5]))) {
            snprintf(buf, sizeof(buf), "/rpbinds%s", rest + 5);
        } else if (!strncmp(rest, "help", 4) && (rest[4] == '\0' || isspace((unsigned char)rest[4]))) {
            snprintf(buf, sizeof(buf), "/rphelp%s", rest + 4);
        } else {
            snprintf(buf, sizeof(buf), "/%s", rest);
        }
        return jkRoleplay_TrySlashChat(buf);
    }

    return 0;
}

/* Console command bridge (maps rp_* registered in sithCommand_Startup -> rp_execute_parsed) */
static int rp_console_cmd_handler(stdDebugConsoleCmd* pCmd, const char* pArgStr)
{
    if (!pCmd || !pCmd->cmdStr[0]) return 0;
    char fullLine[300];
    if (pArgStr && *pArgStr) {
        snprintf(fullLine, sizeof(fullLine), "%s %s", pCmd->cmdStr, pArgStr);
    } else {
        snprintf(fullLine, sizeof(fullLine), "%s", pCmd->cmdStr);
    }
    return jkRoleplay_ExecCommand(fullLine);
}

/* =========================================================================
 * Native OpenJKDF2 RP COG Verbs (13 Shared Contract Verbs)
 * ========================================================================= */

static void rpCog_GetPose(sithCog* ctx)
{
    SithThing* pThing = sithCogExec_PopThing(ctx);
    sithCogExec_PushInt(ctx, jkRoleplay_GetPose(pThing));
}

static void rpCog_SetPose(sithCog* ctx)
{
    int poseId = sithCogExec_PopInt(ctx);
    SithThing* pThing = sithCogExec_PopThing(ctx);
    sithCogExec_PushInt(ctx, jkRoleplay_SetPose(pThing, poseId));
}

static void rpCog_PlayEmote(sithCog* ctx)
{
    int emoteId = sithCogExec_PopInt(ctx);
    SithThing* pThing = sithCogExec_PopThing(ctx);
    sithCogExec_PushInt(ctx, jkRoleplay_PlayEmote(pThing, emoteId));
}

static void rpCog_SitOnThing(sithCog* ctx)
{
    SithThing* pTarget = sithCogExec_PopThing(ctx);
    SithThing* pPlayer = sithCogExec_PopThing(ctx);
    sithCogExec_PushInt(ctx, jkRoleplay_SitOnThing(pPlayer, pTarget, NULL));
}

static void rpCog_StandUp(sithCog* ctx)
{
    SithThing* pPlayer = sithCogExec_PopThing(ctx);
    sithCogExec_PushInt(ctx, jkRoleplay_IsOn() && jkRoleplay_StandUp(pPlayer));
}

static void rpCog_IsHolstered(sithCog* ctx)
{
    SithThing* pPlayer = sithCogExec_PopThing(ctx);
    sithCogExec_PushInt(ctx, jkRoleplay_IsHolstered(pPlayer));
}

static void rpCog_SetHolster(sithCog* ctx)
{
    int state = sithCogExec_PopInt(ctx);
    SithThing* pPlayer = sithCogExec_PopThing(ctx);
    jkRoleplay_SetHolster(pPlayer, state);
}

static void rpCog_IsWalking(sithCog* ctx)
{
    SithThing* pPlayer = sithCogExec_PopThing(ctx);
    sithCogExec_PushInt(ctx, pPlayer && pPlayer == rp_get_local_player() && jkRoleplay_IsLocalWalking());
}

static void rpCog_SetWalk(sithCog* ctx)
{
    int state = sithCogExec_PopInt(ctx);
    SithThing* pPlayer = sithCogExec_PopThing(ctx);
    jkRoleplay_SetWalking(pPlayer, state);
}

static void rpCog_GetCredits(sithCog* ctx)
{
    SithThing* pPlayer = sithCogExec_PopThing(ctx);
    sithCogExec_PushInt(ctx, jkRoleplay_GetCredits(pPlayer));
}

static void rpCog_AddCredits(sithCog* ctx)
{
    int delta = sithCogExec_PopInt(ctx);
    SithThing* pPlayer = sithCogExec_PopThing(ctx);
    sithCogExec_PushInt(ctx, jkRoleplay_AddCredits(pPlayer, delta));
}

static void rpCog_SetTimeOfDay(sithCog* ctx)
{
    flex_t hour = sithCogExec_PopFlex(ctx);
    jkRoleplay_SetTimeOfDayFloat((float)hour);
}

static void rpCog_SetPeaceMode(sithCog* ctx)
{
    int enabled = sithCogExec_PopInt(ctx);
    jkRoleplay_SetPeaceMode(enabled);
}

void jkRoleplay_RegisterCogVerbs(void)
{
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_GetPose,      "rpgetpose");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_SetPose,      "rpsetpose");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_PlayEmote,    "rpplayemote");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_SitOnThing,   "rpsitonthing");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_StandUp,      "rpstandup");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_IsHolstered,  "rpisholstered");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_SetHolster,   "rpsetholster");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_IsWalking,    "rpiswalking");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_SetWalk,      "rpsetwalk");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_GetCredits,   "rpgetcredits");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_AddCredits,   "rpaddcredits");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_SetTimeOfDay, "rpsettimeofday");
    sithCog_RegisterFunction(sithCog_g_pSymbolTable, rpCog_SetPeaceMode, "rpsetpeacemode");
}

/* =========================================================================
 * Startup, Lifecycle & Tick
 * ========================================================================= */

void jkRoleplay_StartupCvars(void)
{
    sithCvar_RegisterBool("rp_auto_thirdperson", 1, &s_cvarAutoThirdPerson, CVARFLAG_GLOBAL);
    sithCvar_RegisterBool("rp_hud_prompts", 1, &s_cvarHudPrompts, CVARFLAG_GLOBAL);
    sithCvar_RegisterInt("rp_credits", 100, &s_cvarCredits, CVARFLAG_GLOBAL);
    /* Pass char[SITHCVAR_MAX_STRLEN] buffers directly (NOT &buf) per sithCvar_UpdateLinkInternal */
    sithCvar_RegisterStr("rp_name", "Kyle", s_cvarRpName, CVARFLAG_GLOBAL);
    sithCvar_RegisterStr("rp_title", "", s_cvarRpTitle, CVARFLAG_GLOBAL);

    rp_ensure_player_wallets();
    s_rp.poseTrack = -1;
    s_rp.emoteTrack = -1;
    s_rp.targetThingIdx = -1;
    s_rp.timeHour = -1.0f;
}

void jkRoleplay_PreloadStaticKeyframes(void)
{
    /* Deterministic static-world preload (0x8000 | idx) in Emote ID order 1..15 plus
     * 16th key rp_sit_armed.key so every MP peer gets identical static IDs for DSS_PLAYKEY. */
    if (!sithWorld_g_pStaticWorld || !sithWorld_g_pStaticWorld->aKeyframes)
        return;

    SithWorld* prevLast = sithWorld_g_pLastLoadedWorld;
    sithWorld_g_pLastLoadedWorld = sithWorld_g_pStaticWorld;
    for (int id = 1; id <= JKRP_EMOTE_MAX; ++id) {
        const jkRpEmoteSpec* spec = jkRoleplay_GetEmoteSpec(id);
        if (!spec || !spec->keyFilename) continue;
        if (sithPuppet_pKeyHashtable && stdHashtbl_Find(sithPuppet_pKeyHashtable, spec->keyFilename))
            continue;
        if (sithWorld_g_pStaticWorld->numKeyframes >= sithWorld_g_pStaticWorld->sizeKeyframes)
            break;
        sithKeyFrame_LoadEntry(spec->keyFilename);
    }
    if ((!sithPuppet_pKeyHashtable || !stdHashtbl_Find(sithPuppet_pKeyHashtable, JKRP_KEY_SIT_ARMED)) &&
        sithWorld_g_pStaticWorld->numKeyframes < sithWorld_g_pStaticWorld->sizeKeyframes) {
        sithKeyFrame_LoadEntry(JKRP_KEY_SIT_ARMED);
    }
    sithWorld_g_pLastLoadedWorld = prevLast;
}

static void rp_restore_time_snapshot_in_place(void)
{
    SithWorld* pWorld = sithWorld_g_pCurrentWorld;
    if (!pWorld || s_rp.timeWorld != pWorld || !s_rp.sectorSnaps || !pWorld->aSectors)
        return;

    int nSec = (s_rp.numSectorSnaps < pWorld->numSectors) ? s_rp.numSectorSnaps : pWorld->numSectors;
    for (int i = 0; i < nSec; ++i) {
        pWorld->aSectors[i].ambientLight = s_rp.sectorSnaps[i].ambientLight;
        pWorld->aSectors[i].extraLight = s_rp.sectorSnaps[i].extraLight;
        pWorld->aSectors[i].tint = s_rp.sectorSnaps[i].tint;
    }
    if (s_rp.surfaceExtraSnaps && pWorld->surfaces) {
        int nSurf = (s_rp.numSurfaceSnaps < pWorld->numSurfaces) ? s_rp.numSurfaceSnaps : pWorld->numSurfaces;
        for (int i = 0; i < nSurf; ++i) {
            pWorld->surfaces[i].surfaceInfo.face.extraLight = s_rp.surfaceExtraSnaps[i];
        }
    }
}

void jkRoleplay_BeforeSave(void)
{
    SithThing* pPlayer = rp_get_local_player();
    if (pPlayer && jkRoleplay_IsLockedPoseId(s_rp.pose)) {
        /* Stand up before serializing .jks so collide=0 / !USEGRAVITY / NOTHRUST never softlock a saved game! */
        jkRoleplay_StandUp(pPlayer);
    }
    s_rp.saveRestoredTime = 0;
    if (s_rp.timeActive) {
        s_rp.saveRestoredTime = 1;
        s_rp.savePrevTimeHour = s_rp.timeHour;
        rp_restore_time_snapshot_in_place();
    }
}

void jkRoleplay_AfterSave(void)
{
    if (s_rp.saveRestoredTime) {
        float h = s_rp.savePrevTimeHour;
        s_rp.saveRestoredTime = 0;
        jkRpTimePreset preset;
        jkRoleplay_EvalTimeOfDay(h, &preset);
        rp_apply_time_preset(&preset);
    }
}

void jkRoleplay_StartupCommands(void)
{
    static const char* const kConsoleCmds[] = {
        "rp_sit", "rp_sitground", "rp_sleep", "rp_stand",
        "rp_emote", "rp_me", "rp_ooc", "rp_say", "rp_whisper", "rp_shout", "rp_pa",
        "rp_roll", "rp_name", "rp_title",
        "rp_walk", "rp_holster", "rp_peace", "rp_cam", "rp_photo",
        "rp_lock", "rp_unlock", "rp_knock",
        "rp_skin", "rp_credits", "rp_pay", "rp_givecredits",
        "rp_time", "rp_spawnprop", "rp_delprop",
        "rp_binds", "rp_help"
    };
    for (size_t i = 0; i < sizeof(kConsoleCmds) / sizeof(kConsoleCmds[0]); ++i) {
        sithConsole_RegisterCommand(rp_console_cmd_handler, kConsoleCmds[i], 0);
    }
}

void jkRoleplay_OnLevelReset(void)
{
    if (s_rp.photoMode) {
        Main_bNoHUD = s_rp.photoSavedNoHud;
    }
    /* Clear seated torso/neck swivel yaw on local player if still valid during same-map QuickLoad */
    rp_reset_head_yaw(rp_get_local_player());
    /* Restore original sector/surface lighting before freeing snapshot (crucial for same-map QuickLoad!) */
    if (s_rp.timeActive) {
        rp_restore_time_snapshot_in_place();
    }
    rp_free_time_snapshot();
    jkRoleplay_LockTableClear(&s_rp.doorLocks);

    int keepWalk = s_rp.walkMode;
    int keepCredits = s_rp.credits.balance;

    memset(&s_rp, 0, sizeof(s_rp));
    s_rp.poseTrack = -1;
    s_rp.emoteTrack = -1;
    s_rp.targetThingIdx = -1;
    s_rp.timeHour = -1.0f;
    s_rp.walkMode = keepWalk;
    rp_ensure_player_wallets();
    jkRoleplay_CreditsInit(&s_rp.credits, keepCredits > 0 ? keepCredits : s_cvarCredits);
}

void jkRoleplay_OnStaticWorldFree(void)
{
    rp_free_standalone_keys();
}

void jkRoleplay_OnPlayerDeath(SithThing* pPlayer)
{
    if (!pPlayer || pPlayer != rp_get_local_player()) return;
    rp_stop_track(pPlayer, &s_rp.emoteTrack, &s_rp.emoteTrackGuid, 0.0f);
    rp_stop_track(pPlayer, &s_rp.poseTrack, &s_rp.poseTrackGuid, 0.0f);

    if (s_rp.hasSavedState) {
        pPlayer->physicsParams.flags = s_rp.savedPhysicsFlags;
        pPlayer->collide = s_rp.savedCollide;
        rdVector_Copy3(&pPlayer->actorParams.eyeOffset, &s_rp.savedEyeOffset);
    }
    if (s_rp.holstered) {
        pPlayer->flags = (pPlayer->flags & ~SITH_TF_RENDERWEAPON) | s_rp.savedRenderWeaponFlag;
        s_rp.holstered = 0;
    }
    s_rp.pose = JKRP_POSE_NONE;
    s_rp.activeEmoteId = JKRP_EMOTE_NONE;
    s_rp.seatedArmed = 0;
    s_rp.hasSavedState = 0;
    s_rp.lockTransform = 0;
    s_rp.hasTargetThing = 0;
    s_rp.targetThingIdx = -1;
    s_rp.targetThingSig = 0;
    s_rp.targetFurnClass = JKRP_FURN_NONE;
    s_rp.targetModel[0] = '\0';
    s_rp.targetWasCapturedToilet = 0;
    s_rp.orbitCam = 0;
    s_rp.promptText[0] = '\0';
    rp_reset_head_yaw(pPlayer);
}

void jkRoleplay_OnPlayerRespawn(SithThing* pPlayer)
{
    jkRoleplay_OnPlayerDeath(pPlayer);
}

static void rp_release_overrides(void)
{
    // The pose owns real physics, camera and render state until released.
    SithThing* player = rp_get_local_player();
    if (player) {
        if (s_rp.orbitCam) rp_set_orbit_cam(player, 0);
        if (s_rp.pose != JKRP_POSE_NONE || s_rp.hasSavedState) jkRoleplay_StandUp(player);
        if (s_rp.holstered) jkRoleplay_SetHolster(player, 0);
    }
    if (s_rp.photoMode) rp_set_photo_mode(0);
    if (s_rp.timeActive) {
        rp_restore_time_snapshot_in_place();
        rp_free_time_snapshot();
    }
    s_rp.peaceMode = 0;
    s_rp.promptText[0] = '\0';
}

void jkRoleplay_Tick(flex_t deltaSecs)
{
    (void)deltaSecs;
    if (!jkRoleplay_IsOn()) {
        rp_release_overrides();
        return;
    }

    /* Keep credits synced with loaded global CVAR */
    if (s_rp.credits.balance != s_cvarCredits && s_cvarCredits >= 0) {
        s_rp.credits.balance = s_cvarCredits;
    }

    SithThing* pPlayer = rp_get_local_player();
    if (!pPlayer || (pPlayer->flags & SITH_TF_DEAD)) {
        s_rp.promptText[0] = '\0';
        return;
    }

    if (rp_is_in_duel(pPlayer)) {
        if (jkRoleplay_IsLockedPoseId(s_rp.pose))
            jkRoleplay_StandUp(pPlayer);
        if (s_rp.holstered)
            jkRoleplay_SetHolster(pPlayer, 0);
        if (s_rp.orbitCam)
            rp_set_orbit_cam(pPlayer, 0);
        s_rp.promptText[0] = '\0';
        return;
    }

    /* Check if target furniture was destroyed while seated/sleeping */
    if (s_rp.hasTargetThing && !rp_validate_thing_ref(s_rp.targetThingIdx, s_rp.targetThingSig)) {
        jkRoleplay_StandUp(pPlayer);
    }

    /* Enforce locked pose transform & sleep spine pitch lock.
     * - Same-tick / <=60ms window after pose start: adopt COG SetThingPos/SetThingLook refinements
     *   (e.g. rp_furniture.cog multi-seat & custom offset/facing overrides) into lockedPos/lockedOrient!
     * - After that window: if an external teleport (warp / teleporter COG) moved the player > 0.35 JKU,
     *   release the pose cleanly IN PLACE without snapping position back to the old sector! */
    if (jkRoleplay_IsLockedPoseId(s_rp.pose)) {
        if (s_rp.lockTransform) {
            uint32_t poseAgeMs = sithTime_g_msecGameTime - s_rp.poseStartMs;
            rdVector3 drift;
            rdVector_Sub3(&drift, &pPlayer->position, &s_rp.lockedPos);
            flex_t driftSq = drift.x * drift.x + drift.y * drift.y + drift.z * drift.z;

            if (poseAgeMs <= 60 && driftSq <= (1.0f * 1.0f)) {
                /* Adopt same-tick COG placement (SetThingPos / SetThingLook) + keep sector synced */
                if (driftSq > (1e-6f) && pPlayer->sector) {
                    rdVector3 newPos = pPlayer->position;
                    SithSector* destSec = sithCollision_FindSectorInRadius(pPlayer->sector, &s_rp.lockedPos, &newPos, 0.0f);
                    if (destSec && destSec != pPlayer->sector) {
                        sithThing_SetSector(pPlayer, destSec, 0);
                    }
                }
                rdVector_Copy3(&s_rp.lockedPos, &pPlayer->position);
                rdMatrix_Copy34(&s_rp.lockedOrient, &pPlayer->orient);
                rdVector_Zero3(&pPlayer->physicsParams.vel);
                rdVector_Zero3(&pPlayer->physicsParams.acceleration);
            } else if (driftSq > (0.35f * 0.35f)) {
                rp_stop_track(pPlayer, &s_rp.emoteTrack, &s_rp.emoteTrackGuid, 0.0f);
                rp_stop_track(pPlayer, &s_rp.poseTrack, &s_rp.poseTrackGuid, 0.0f);
                if (s_rp.hasSavedState) {
                    pPlayer->physicsParams.flags = s_rp.savedPhysicsFlags;
                    pPlayer->collide = s_rp.savedCollide;
                    rdVector_Copy3(&pPlayer->actorParams.eyeOffset, &s_rp.savedEyeOffset);
                    if (s_rp.switchedCamOnPose && !s_rp.orbitCam &&
                        s_rp.savedCamIdx >= 0 && s_rp.savedCamIdx < 2) {
                        sithCamera_SetCurrentCamera(&sithCamera_g_aCameras[s_rp.savedCamIdx]);
                    }
                }
                s_rp.pose = JKRP_POSE_NONE;
                s_rp.activeEmoteId = JKRP_EMOTE_NONE;
                s_rp.seatedArmed = 0;
                s_rp.hasSavedState = 0;
                s_rp.lockTransform = 0;
                s_rp.hasTargetThing = 0;
                s_rp.targetThingIdx = -1;
                s_rp.targetThingSig = 0;
                s_rp.targetFurnClass = JKRP_FURN_NONE;
                s_rp.targetModel[0] = '\0';
                s_rp.targetWasCapturedToilet = 0;
                s_rp.switchedCamOnPose = 0;
                rp_reset_head_yaw(pPlayer);
            } else {
                rdVector_Copy3(&pPlayer->position, &s_rp.lockedPos);
                rdMatrix_Copy34(&pPlayer->orient, &s_rp.lockedOrient);
                rdVector_Zero3(&pPlayer->physicsParams.vel);
                rdVector_Zero3(&pPlayer->physicsParams.acceleration);
            }
        }
        if (s_rp.pose == JKRP_POSE_SLEEP) {
            rp_zero_sleep_spine(pPlayer);
        } else if (s_rp.pose == JKRP_POSE_SIT) {
            /* Dynamically swap between relaxed rp_sit.key (fists/saber/holstered)
             * and lower-body rp_sit_armed.key (guns 2..9) when weapon changes while seated! */
            int wantArmed = rp_is_seated_gun(pPlayer);
            if (wantArmed != s_rp.seatedArmed) {
                rp_apply_sit_pose_track(pPlayer, wantArmed);
            } else if (s_rp.seatedArmed) {
                rp_ensure_armed_stand_track(pPlayer);
            }
        }
    }

    /* Track one-shot emote completion */
    if (s_rp.emoteTrack >= 0 && pPlayer->renderData.puppet) {
        if (s_rp.emoteTrack >= RDPUPPET_MAX_TRACKS ||
            pPlayer->renderData.puppet->aTracks[s_rp.emoteTrack].status == 0) {
            s_rp.emoteTrack = -1;
            s_rp.emoteTrackGuid = 0;
            if (s_rp.pose == JKRP_POSE_EMOTE) {
                s_rp.pose = JKRP_POSE_NONE;
                s_rp.activeEmoteId = JKRP_EMOTE_NONE;
            }
        }
    }

    /* Update HUD context prompt (~10 Hz lightweight look probe) */
    uint32_t nowMs = sithTime_g_msecGameTime;
    if (jkRoleplay_IsLockedPoseId(s_rp.pose)) {
        snprintf(s_rp.promptText, sizeof(s_rp.promptText), "[Activate / Move] Stand Up");
    } else if (nowMs - s_rp.lastProbeMs >= 100 || nowMs < s_rp.lastProbeMs) {
        s_rp.lastProbeMs = nowMs;
        jkRpProbeResult probe;
        rp_probe_look_target(pPlayer, &probe);
        if (probe.found) {
            if (probe.isLedge) {
                snprintf(s_rp.promptText, sizeof(s_rp.promptText), "[Activate] Sit on Ledge");
            } else if (probe.pThing) {
                const char* verb = (probe.furnClass == JKRP_FURN_BED) ? "Sleep on" : "Sit on";
                const char* disp = jkRoleplay_GetFurnitureDisplayName(
                    rp_get_model_name(probe.pThing),
                    rp_get_template_name(probe.pThing),
                    probe.furnClass
                );
                snprintf(s_rp.promptText, sizeof(s_rp.promptText), "[Activate] %s %s", verb, disp);
            }
        } else {
            s_rp.promptText[0] = '\0';
        }
    }
}

/* =========================================================================
 * HUD Context Prompt & Stance Indicator
 * ========================================================================= */

static void rp_build_stance_badge(char* outBuf, size_t outSize)
{
    outBuf[0] = '\0';
    size_t pos = 0;

    if (jkRoleplay_IsLockedPoseId(s_rp.pose)) {
        const char* pName = jkRoleplay_GetPoseName(s_rp.pose);
        char upper[24];
        size_t i = 0;
        for (; pName[i] && i + 1 < sizeof(upper); ++i)
            upper[i] = (char)toupper((unsigned char)pName[i]);
        upper[i] = '\0';
        pos += (size_t)snprintf(outBuf + pos, outSize - pos, "[%s] ", upper);
        if (s_rp.pose == JKRP_POSE_SIT && s_rp.seatedArmed && pos + 10 < outSize) {
            pos += (size_t)snprintf(outBuf + pos, outSize - pos, "[ARMED] ");
        }
    }
    if (s_rp.walkMode && pos + 10 < outSize)
        pos += (size_t)snprintf(outBuf + pos, outSize - pos, "[WALK] ");
    if (s_rp.holstered && pos + 12 < outSize)
        pos += (size_t)snprintf(outBuf + pos, outSize - pos, "[HOLSTER] ");
    if (s_rp.peaceMode && pos + 10 < outSize)
        pos += (size_t)snprintf(outBuf + pos, outSize - pos, "[PEACE] ");
    if (s_rp.orbitCam && pos + 10 < outSize)
        pos += (size_t)snprintf(outBuf + pos, outSize - pos, "[ORBIT] ");

    if (pos > 0 && outBuf[pos - 1] == ' ')
        outBuf[pos - 1] = '\0';
}

void jkRoleplay_DrawHudGPU(void)
{
    if (!jkRoleplay_IsOn() || !s_cvarHudPrompts || s_rp.photoMode || Main_bNoHUD)
        return;
    if (!jkHud_pMsgFontSft) return;

    int screenW = (int)Video_format.width;
    int screenH = (int)Video_format.height;
    if (screenW <= 0 || screenH <= 0) return;

    int fontH = (int)((flex_t)stdFont_GetHeight(jkHud_pMsgFontSft) * jkPlayer_hudScale);
    if (fontH < 10) fontH = 12;

    if (s_rp.promptText[0]) {
        uint32_t w = stdFont_DrawAsciiWidth(jkHud_pMsgFontSft, 0, 0, screenW, s_rp.promptText, 1, jkPlayer_hudScale);
        int x = (screenW > (int)w) ? (screenW - (int)w) / 2 : 4;
        int y = (screenH * 78) / 100;
        stdFont_DrawAsciiGPU(jkHud_pMsgFontSft, (unsigned int)x, y, screenW, s_rp.promptText, 1, jkPlayer_hudScale);
    }

    char badge[128];
    rp_build_stance_badge(badge, sizeof(badge));
    if (badge[0]) {
        uint32_t w = stdFont_DrawAsciiWidth(jkHud_pMsgFontSft, 0, 0, screenW, badge, 1, jkPlayer_hudScale);
        int x = (screenW > (int)w) ? (screenW - (int)w) / 2 : 4;
        int y = screenH - fontH - 8;
        stdFont_DrawAsciiGPU(jkHud_pMsgFontSft, (unsigned int)x, y, screenW, badge, 1, jkPlayer_hudScale);
    }
}

void jkRoleplay_DrawHudSoftware(void)
{
    if (!jkRoleplay_IsOn() || !s_cvarHudPrompts || s_rp.photoMode || Main_bNoHUD)
        return;
    if (!jkHud_pMsgFontSft || !Video_pMenuBuffer) return;

    int screenW = (int)Video_format.width;
    int screenH = (int)Video_format.height;
    if (screenW <= 0 || screenH <= 0) return;

    if (s_rp.promptText[0]) {
        int x = screenW / 2 - (int)(strlen(s_rp.promptText) * 3);
        if (x < 4) x = 4;
        int y = (screenH * 78) / 100;
        stdFont_DrawAscii(Video_pMenuBuffer, jkHud_pMsgFontSft, (unsigned int)x, y, screenW, s_rp.promptText, 0);
    }

    char badge[128];
    rp_build_stance_badge(badge, sizeof(badge));
    if (badge[0]) {
        int x = screenW / 2 - (int)(strlen(badge) * 3);
        if (x < 4) x = 4;
        int y = screenH - 18;
        stdFont_DrawAscii(Video_pMenuBuffer, jkHud_pMsgFontSft, (unsigned int)x, y, screenW, badge, 0);
    }
}

/* =========================================================================
 * Agent Workspace Telemetry Snapshot
 * ========================================================================= */

void jkRoleplay_GetTelemetry(jkRpTelemetry* outTelemetry)
{
    if (!outTelemetry) return;
    memset(outTelemetry, 0, sizeof(*outTelemetry));

    SithThing* pPlayer = rp_get_local_player();

    outTelemetry->pose = s_rp.pose;
    outTelemetry->poseName = jkRoleplay_GetPoseName(s_rp.pose);
    outTelemetry->targetThing = s_rp.hasTargetThing ? s_rp.targetThingIdx : -1;
    snprintf(outTelemetry->targetModel, sizeof(outTelemetry->targetModel), "%s", s_rp.targetModel);
    outTelemetry->walkMode = s_rp.walkMode;
    outTelemetry->holstered = s_rp.holstered;
    outTelemetry->peaceMode = s_rp.peaceMode;
    outTelemetry->orbitCam = s_rp.orbitCam;
    outTelemetry->photoMode = s_rp.photoMode;
    outTelemetry->seatedArmed = (s_rp.pose == JKRP_POSE_SIT && s_rp.seatedArmed) ? 1 : 0;
    outTelemetry->headYaw = pPlayer ? (float)pPlayer->actorParams.headPYR.y : 0.0f;
    outTelemetry->timeOfDay = s_rp.timeActive ? s_rp.timeHour : -1.0f;
    outTelemetry->credits = s_rp.credits.balance;
    snprintf(outTelemetry->rpName, sizeof(outTelemetry->rpName), "%.63s",
             s_cvarRpName[0] ? s_cvarRpName : "Kyle");
    snprintf(outTelemetry->rpTitle, sizeof(outTelemetry->rpTitle), "%.63s",
             s_cvarRpTitle[0] ? s_cvarRpTitle : "");
    snprintf(outTelemetry->promptText, sizeof(outTelemetry->promptText), "%s", s_rp.promptText);
    snprintf(outTelemetry->lastNotice, sizeof(outTelemetry->lastNotice), "%s", s_rp.lastNotice);
}
