#ifndef _GAMEPLAY_JKROLEPLAY_H
#define _GAMEPLAY_JKROLEPLAY_H

#include "types.h"
#include "Gameplay/jkRoleplayPure.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct jkRpTelemetry {
    int pose;
    const char* poseName;
    int targetThing;
    char targetModel[64];
    int walkMode;
    int holstered;
    int peaceMode;
    int orbitCam;
    int photoMode;
    int seatedArmed;
    float headYaw;
    float timeOfDay;
    int credits;
    char rpName[64];
    char rpTitle[64];
    char promptText[128];
    char lastNotice[256];
} jkRpTelemetry;

/* Startup / Shutdown / Lifecycle */
void jkRoleplay_StartupCvars(void);
void jkRoleplay_StartupCommands(void);
void jkRoleplay_RegisterCogVerbs(void);
void jkRoleplay_PreloadStaticKeyframes(void);
void jkRoleplay_BeforeSave(void);
void jkRoleplay_AfterSave(void);
void jkRoleplay_OnLevelReset(void);
void jkRoleplay_OnStaticWorldFree(void);
void jkRoleplay_OnPlayerDeath(SithThing* pPlayer);
void jkRoleplay_OnPlayerRespawn(SithThing* pPlayer);
void jkRoleplay_Tick(flex_t deltaSecs);

/* Activate / Interaction Hooks */
int jkRoleplay_PreActivate(SithThing* pPlayer);
int jkRoleplay_IsDoorLocked(SithThing* pThing);
int jkRoleplay_ShouldInterceptCapturedThing(SithThing* pThing);
int jkRoleplay_TryActivateFallback(
    SithThing* pPlayer,
    SithThing* pHitThing,
    const rdVector3* pHitThingPos,
    SithSurface* pHitSurface,
    const rdVector3* pHitSurfacePos,
    const rdVector3* pEyePos,
    const rdVector3* pLookDir,
    SithSector* pEyeSector
);

/* Pose, Sit, Sleep, Emote API */
int jkRoleplay_GetPose(SithThing* pThing);
int jkRoleplay_SetPose(SithThing* pThing, int poseId);
int jkRoleplay_PlayEmote(SithThing* pThing, int emoteId);
int jkRoleplay_SitOnThing(SithThing* pPlayer, SithThing* pTarget, const rdVector3* pWorldHitPos);
int jkRoleplay_StandUp(SithThing* pPlayer);

/* Puppet & Head Pitch/Yaw Hooks */
int jkRoleplay_ShouldSuppressLocomotion(SithThing* pThing);
int jkRoleplay_ShouldLockTorsoPitch(SithThing* pThing);
int jkRoleplay_IsSeatedSwivelAllowed(SithThing* pThing);

/* Controls, Movement, Holster, Peace, Camera Hooks */
int jkRoleplay_HandlePlayerControls(SithThing* pPlayer, flex_t deltaSecs);
int jkRoleplay_ShouldBlockWeaponFire(SithThing* pPlayer);
int jkRoleplay_IsLocalWalking(void);
void jkRoleplay_SetWalking(SithThing* pPlayer, int enabled);
int jkRoleplay_IsLocalHolstered(void);
int jkRoleplay_IsHolstered(SithThing* pPlayer);
void jkRoleplay_SetHolster(SithThing* pPlayer, int enabled);
int jkRoleplay_IsPeaceMode(void);
void jkRoleplay_SetPeaceMode(int enabled);
int jkRoleplay_ShouldBlockDamage(SithThing* pActor, SithThing* pAttackerOrWeapon);
int jkRoleplay_UpdateOrbitCamera(SithCamera* pCamera, SithThing* pFocusThing);
int jkRoleplay_IsOrbitCamActive(void);
int jkRoleplay_HandleOrbitZoom(int delta);
int jkRoleplay_IsPhotoMode(void);

/* Credits & Time of Day */
int jkRoleplay_GetCredits(SithThing* pPlayer);
int jkRoleplay_AddCredits(SithThing* pPlayer, int delta);
int jkRoleplay_SetTimeOfDayFloat(float hour);

/* Chat Slash Commands & Console Entry Point */
int jkRoleplay_TrySlashChat(const char* pText);
int jkRoleplay_ExecCommand(const char* pCmdLine);

/* HUD Rendering */
void jkRoleplay_DrawHudGPU(void);
void jkRoleplay_DrawHudSoftware(void);

/* Agent Workspace Telemetry */
void jkRoleplay_GetTelemetry(jkRpTelemetry* outTelemetry);

#ifdef __cplusplus
}
#endif

#endif /* _GAMEPLAY_JKROLEPLAY_H */
