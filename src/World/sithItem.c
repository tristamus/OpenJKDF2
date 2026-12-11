#include "sithItem.h"
#ifdef PLATFORM_WSRELAY
#include "Gameplay/sithDuelCombat.h"
#endif

#include "General/stdConffile.h"
#include "Gameplay/sithTime.h"
#include "World/sithThing.h"
#include "Cog/sithCog.h"
#include "Engine/sithCollision.h"
#include "World/jkPlayer.h"
#include "World/sithSector.h"
#include "World/sithSurface.h"
#include "World/sithWorld.h"
#include "Primitives/rdMath.h"
#include "Dss/sithDSSThing.h"
#include "Main/Main.h"
#include "jk.h"

int sithItem_PlayerCollisionHandler(SithThing *pItem, SithThing *pPlayer, SithCollision *pCollision, int a5)
{
#ifdef PLATFORM_WSRELAY
    if (sithDuelCombat_Phase(pPlayer)) return 0;
#endif
    if ( !sithNet_isMulti || (!(pPlayer->flags & SITH_TF_INVULN)) )
    {
        // MOTS added
        if (Main_bMotsCompat && (pPlayer->actorParams.flags & (THING_TYPEFLAGS_40000 | THING_TYPEFLAGS_8000000))) return 0;

        if ( sithCollision_HasLOS(pPlayer, pItem, 0) && pItem->itemParams.msecLastTouchTime < sithTime_g_msecGameTime )
        {
            sithCog_ThingSendMessage(pItem, pPlayer, SITH_MESSAGE_TOUCHED);
            pItem->itemParams.msecLastTouchTime = sithTime_g_msecGameTime + 500;
        }
    }

    return 0;
}

// Added: a line-of-sight ray that ends exactly on a solid surface counts as
// hitting it, so an item whose centre sits exactly on a floor (the thermal
// detonators in JK's m2 and m10, and in most MotS deathmatch maps) fails
// sithCollision_HasLOS from almost everywhere. That blocks pickups and Force
// Pull's target. Move such items just off the surface. Running this twice
// doesn't move them again.
#define SITHITEM_SURFACE_EPSILON (0.0001)
#define SITHITEM_SURFACE_NUDGE (0.001)
static void sithItem_NudgeOffSurfaces(SithThing *pThing)
{
    SithSector* pSector = pThing->sector;
    if (!pSector || !sithWorld_g_pCurrentWorld || !sithWorld_g_pCurrentWorld->aVertices)
        return;

    for (int i = 0; i < pSector->numSurfaces; i++)
    {
        SithSurface* pSurface = &pSector->surfaces[i];
        rdFace* pFace = &pSurface->surfaceInfo.face;

        // The same surfaces sithCollision_HasLOS stops at
        if (pSurface->pAdjoin ? (pSurface->pAdjoin->flags & SITHSURF_ADJOIN_VISIBLE) : !(pSurface->flags & SITH_SURFACE_HAS_COLLISION))
            continue;
        if (!pFace->numVertices || !pFace->vertexPosIdx)
            continue;

        flex_t dist = rdMath_DistancePointToPlane(&pThing->position, &pFace->normal, &sithWorld_g_pCurrentWorld->aVertices[pFace->vertexPosIdx[0]]);
        if (dist > -SITHITEM_SURFACE_EPSILON && dist < SITHITEM_SURFACE_EPSILON)
            rdVector_ScaleAdd3Acc(&pThing->position, &pFace->normal, SITHITEM_SURFACE_NUDGE - dist);
    }
}

void sithItem_Initialize(SithThing *pThing)
{
#ifdef JKM_PARAMS
    pThing->itemParams.respawnFactor = 0.9;
#endif
    sithItem_NudgeOffSurfaces(pThing); // Added
    rdVector_Copy3(&pThing->itemParams.position, &pThing->position);
    pThing->itemParams.sector = pThing->sector;
}

void sithItem_SetItemTaken(SithThing *pItem, SithThing *pSrcThing, int bNoMultiSync)
{
#ifdef PLATFORM_WSRELAY
    if (sithDuelCombat_Phase(pSrcThing)) return;
#endif
    if (sithNet_isMulti && !bNoMultiSync)
    {
        sithDSSThing_Take(pItem, pSrcThing, 255);
        if (Main_bMotsCompat && !sithNet_isServer) {
            if (pItem->collide == SITH_COLLIDE_SPHERE) {
                pItem->collide = SITH_COLLIDE_NONE;
                pItem->flags = pItem->flags | SITH_TF_10;
                return;
            }
        }
        return;
    }

    if ( pSrcThing == sithPlayer_g_pLocalPlayerThing )
    {
        sithCog_ThingSendMessage(pItem, pSrcThing, SITH_MESSAGE_TAKEN);
    }

    if ( (pItem->itemParams.flags & SITH_ITEM_RESPAWN_SP && !sithNet_isMulti) 
         || (pItem->itemParams.flags & SITH_ITEM_RESPAWN_MP && sithNet_isMulti) )
    {
        pItem->flags |= SITH_TF_DISABLED;

        // MOTS added
#ifdef JKM_PARAMS
        if (Main_bMotsCompat) {
            if (pItem->collide == SITH_COLLIDE_NONE) {
                pItem->collide = SITH_COLLIDE_SPHERE;
                pItem->flags &= ~SITH_TF_10;
                pItem->flags |= SITH_TF_DISABLED;
            }
            flex_t val = pItem->itemParams.secRespawnInterval;
            if (pItem->itemParams.respawnFactor != 1.0 && sithNet_isMulti) {
                for (int i = 0; i < jkPlayer_maxPlayers; i++) {
                    if ((jkPlayer_playerInfos[i].flags & 1) && (i != playerThingIdx)) {
                        val *= pItem->itemParams.respawnFactor;
                    }
                }
            }

            pItem->msecLifeLeft = (int)(val * 1000.0 * (_frand() + 0.75));
        }
        else 
#endif
        {
            pItem->msecLifeLeft = (int)(pItem->itemParams.secRespawnInterval * 1000.0);
        }
    }
    else
    {
        sithThing_DestroyThing(pItem);
    }
}

void sithItem_DestroyItem(SithThing *pItem)
{
    if ( sithNet_isMulti && !sithNet_isServer )
    {
        // Added: dynamic non-respawning pickups (backpacks, Force-Pulled guns)
        // normally expire on the host, but if the host missed their creation,
        // destroyed them out-of-sector, or dropped the removal, setting
        // msecLifeLeft = 0 leaves them on screen forever. Wait one 5 s grace
        // window (reset when a state sync arrives with msecLifeLeft > 0), then
        // clean up. The window is longer than the host's 3 s in-view extension,
        // so one late or missing extension sync does not remove a live pickup.
        if ( !(pItem->itemParams.flags & SITH_ITEM_RESPAWN_MP) && (((uint32_t)pItem->guid >> 16) - 1u) < (uint32_t)JKPLAYER_NUM_INFOS )
        {
            if ( !pItem->itemParams.field_1E )
            {
                pItem->itemParams.field_1E = 1;
                pItem->msecLifeLeft = 5000;
                return;
            }
            sithThing_DestroyThing(pItem);
            return;
        }
        pItem->msecLifeLeft = 0;
        return;
    }

    // TODO verify this, it was kinda weird
    if ( !pItem->itemParams.sector
         || (!sithNet_isMulti && !(pItem->itemParams.flags & SITH_ITEM_RESPAWN_SP))
         || (sithNet_isMulti && !(pItem->itemParams.flags & SITH_ITEM_RESPAWN_MP)))
    {
        // Added: in multiplayer, never keep an unpickupable (collide ==
        // SITH_COLLIDE_NONE) item alive just because the host is looking at it.
        // Single player keeps the original rule: JK.EXE extends any item in view.
        if ( (!sithNet_isMulti || pItem->collide != SITH_COLLIDE_NONE) && pItem->renderFrame + 1 == jkPlayer_currentTickIdx )
            pItem->msecLifeLeft = 3000;
        else
            sithThing_DestroyThing(pItem);
    }
    else
    {
        rdVector_Zero3(&pItem->physicsParams.vel);
        sithThing_ExitSector(pItem);
        sithThing_SetPositionAndOrient(pItem, &pItem->itemParams.position, &pItem->orient);
        sithThing_SetSector(pItem, pItem->itemParams.sector, 1);
        pItem->msecLifeLeft = 0;
        pItem->flags = pItem->flags & ~SITH_TF_DISABLED;
        if (Main_bMotsCompat) {
            if (pItem->collide == SITH_COLLIDE_NONE) {
                pItem->collide = SITH_COLLIDE_SPHERE;
                pItem->flags &= ~SITH_TF_10;
                return;
            }
        }
        sithCog_ThingSendMessage(pItem, pItem, SITH_MESSAGE_RESPAWN);
    }

    if ( sithMessage_g_outputstream )
    {
        // Added: expired destruction only needs one DSS_DESTROYTHING; sending
        // UpdateState followed by a reliable Pos clobbered the single reliable
        // resend slot and skipped GUID tombstoning on peers.
        if ( pItem->flags & SITH_TF_DESTROYED )
        {
            sithDSSThing_DestroyThing(pItem->guid, -1);
        }
        else
        {
            sithDSSThing_UpdateState(pItem, -1, 255);
            sithDSSThing_Pos(pItem, -1, 1);
        }
    }
}

// MOTS altered
int sithItem_ParseArg(StdConffileArg *pArg, SithThing *pThing, int adjNum)
{
    if ( adjNum == THINGPARAM_TYPEFLAGS )
    {
        int tmp;
        if ( _sscanf(pArg->value, "%x", &tmp) == 1 )
        {
            pThing->itemParams.flags = tmp;
            return 1;
        }
    }
    else if ( adjNum == THINGPARAM_RESPAWN )
    {
        pThing->itemParams.secRespawnInterval = _atof(pArg->value);
        return 1;
    }
#ifdef JKM_PARAMS
    else if ( adjNum == THINGPARAM_RESPAWNFACTOR )
    {
        pThing->itemParams.respawnFactor = _atof(pArg->value);
        return 1;
    }
#endif

    return 0;
}
