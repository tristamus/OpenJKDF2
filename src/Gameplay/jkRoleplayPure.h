#ifndef _GAMEPLAY_JKROLEPLAY_PURE_H
#define _GAMEPLAY_JKROLEPLAY_PURE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * Shared Roleplay Mod Contracts (matched with anim-modder and cog-builder)
 * ========================================================================= */

#define JKRP_SIT_HIP_BOTTOM_Z   (-0.040f)
#define JKRP_SLEEP_BACK_Z       (-0.120f)
#define JKRP_FLOOR_CONTACT_Z    (-0.120f)

/* 16th RP keyframe: lower-body-only armed sit (TYPE 0x0070) layering beneath stock gun anims */
#define JKRP_KEY_SIT_ARMED      "rp_sit_armed.key"
#define JKRP_SIT_ARMED_LOW_PRI  2
#define JKRP_SIT_ARMED_HIGH_PRI 6
#define JKRP_SIT_ARMED_FLAGS    0x04
#define JKRP_SEATED_HEAD_YAW_MAX 90.0f

typedef enum jkRpPoseId {
    JKRP_POSE_NONE      = 0,
    JKRP_POSE_SIT       = 1,
    JKRP_POSE_SITGROUND = 2,
    JKRP_POSE_SLEEP     = 3,
    JKRP_POSE_MEDITATE  = 4,
    JKRP_POSE_KNEEL     = 5,
    JKRP_POSE_LEAN      = 6,
    JKRP_POSE_DANCE     = 7,
    JKRP_POSE_SURRENDER = 8,
    JKRP_POSE_EMOTE     = 9,
    JKRP_POSE_COUNT     = 10
} jkRpPoseId;

typedef enum jkRpEmoteId {
    JKRP_EMOTE_NONE      = 0,
    JKRP_EMOTE_BOW       = 1,
    JKRP_EMOTE_WAVE      = 2,
    JKRP_EMOTE_SALUTE    = 3,
    JKRP_EMOTE_DRINK     = 4,
    JKRP_EMOTE_SMOKE     = 5,
    JKRP_EMOTE_CHEER     = 6,
    JKRP_EMOTE_CLAP      = 7,
    JKRP_EMOTE_DANCE     = 8,
    JKRP_EMOTE_MEDITATE  = 9,
    JKRP_EMOTE_KNEEL     = 10,
    JKRP_EMOTE_LEAN      = 11,
    JKRP_EMOTE_SURRENDER = 12,
    JKRP_EMOTE_SITGROUND = 13,
    JKRP_EMOTE_SIT       = 14,
    JKRP_EMOTE_SLEEP     = 15,
    JKRP_EMOTE_MAX       = 15
} jkRpEmoteId;

typedef enum jkRpFurnitureClass {
    JKRP_FURN_NONE   = 0,
    JKRP_FURN_SEAT   = 1,
    JKRP_FURN_BED    = 2,
    JKRP_FURN_TOILET = 3
} jkRpFurnitureClass;

typedef enum jkRpSlashCmdId {
    JKRP_CMD_UNKNOWN = 0,
    JKRP_CMD_SIT,
    JKRP_CMD_SITGROUND,
    JKRP_CMD_SLEEP,
    JKRP_CMD_STAND,
    JKRP_CMD_EMOTE,
    JKRP_CMD_ME,
    JKRP_CMD_OOC,
    JKRP_CMD_SAY,
    JKRP_CMD_WHISPER,
    JKRP_CMD_SHOUT,
    JKRP_CMD_PA,
    JKRP_CMD_ROLL,
    JKRP_CMD_RPNAME,
    JKRP_CMD_RPTITLE,
    JKRP_CMD_WALK,
    JKRP_CMD_HOLSTER,
    JKRP_CMD_PEACE,
    JKRP_CMD_CAM,
    JKRP_CMD_PHOTO,
    JKRP_CMD_LOCK,
    JKRP_CMD_UNLOCK,
    JKRP_CMD_KNOCK,
    JKRP_CMD_SKIN,
    JKRP_CMD_CREDITS,
    JKRP_CMD_PAY,
    JKRP_CMD_GIVECREDITS,
    JKRP_CMD_TIME,
    JKRP_CMD_SPAWNPROP,
    JKRP_CMD_DELPROP,
    JKRP_CMD_RPBINDS,
    JKRP_CMD_RPHELP
} jkRpSlashCmdId;

typedef struct jkRpEmoteSpec {
    jkRpEmoteId emoteId;
    jkRpPoseId poseId;
    const char* name;
    const char* keyFilename;
    const char* actionText;
    int lowPri;
    int highPri;
    int playFlags;
    int isUpperBody;
    int isLockedPose;
} jkRpEmoteSpec;

/* Pure 3D geometry descriptor mirroring rdModel3 Geoset-0 + Hierarchy */
typedef struct jkRpVec3 {
    float x;
    float y;
    float z;
} jkRpVec3;

typedef struct jkRpFaceDesc {
    int numVertices;
    const int* vertexIndices;
    int hasNormal;
    jkRpVec3 normal;
} jkRpFaceDesc;

typedef struct jkRpMeshDesc {
    int numVertices;
    const jkRpVec3* vertices;
    int numFaces;
    const jkRpFaceDesc* faces;
} jkRpMeshDesc;

typedef struct jkRpNodeDesc {
    int meshIdx;       /* -1 if dummy node */
    int parentIdx;     /* -1 if root */
    jkRpVec3 pos;
    jkRpVec3 rot;      /* (pitch, yaw, roll) in degrees, Sith order */
    jkRpVec3 pivot;
} jkRpNodeDesc;

typedef struct jkRpModelDesc {
    int numMeshes;
    const jkRpMeshDesc* meshes;
    int numNodes;
    const jkRpNodeDesc* nodes;
} jkRpModelDesc;

typedef struct jkRpFurnitureGeom {
    int valid;
    float minX, maxX;
    float minY, maxY;
    float minZ, maxZ;
    float width, depth, height;
    float centerX, centerY;
    float seatZ;
    float seatArea;
    float backrestOffsetX, backrestOffsetY;
    float backrestMag;
    int hasBackrest;
    int isMultiSeat;
    int longAxisIsX;          /* 1 if width >= depth, 0 if depth > width */
    float localSeatX;
    float localSeatY;
    float localFaceX;         /* unit 2D local facing vector (bed: head dir; seat: facing dir) */
    float localFaceY;
    int preservePlayerFacing; /* 1 for symmetric round stools */
} jkRpFurnitureGeom;

typedef struct jkRpSlashParsed {
    jkRpSlashCmdId cmdId;
    jkRpEmoteId shortcutEmote; /* non-zero when user typed /bow, /wave, etc. */
    char verb[32];
    char args[256];
} jkRpSlashParsed;

typedef struct jkRpDiceResult {
    int valid;
    int numDice;
    int numSides;
    int modifier;
    int rolls[20];
    int total;
} jkRpDiceResult;

typedef struct jkRpTimePreset {
    int valid;
    int isReset;
    float hour;              /* 0..24, or -1 for reset */
    float ambientScale;      /* multiplier for sector->ambientLight */
    float ambientFloor;      /* minimum ambient floor */
    float surfaceExtraDelta; /* delta added to surface face.extraLight */
    float tintR, tintG, tintB;
    const char* label;
} jkRpTimePreset;

#define JKRP_MAX_LOCKED_DOORS 64

typedef struct jkRpLockedDoorEntry {
    int inUse;
    int thingIdx;
    uint32_t signature;
    char ownerName[64];
} jkRpLockedDoorEntry;

typedef struct jkRpDoorLockTable {
    jkRpLockedDoorEntry entries[JKRP_MAX_LOCKED_DOORS];
} jkRpDoorLockTable;

typedef struct jkRpCreditAccount {
    int balance;
} jkRpCreditAccount;

/* Emote / Pose specification tables */
const char* jkRoleplay_GetPoseName(int poseId);
int jkRoleplay_IsLockedPoseId(int poseId);
const jkRpEmoteSpec* jkRoleplay_GetEmoteSpec(int emoteId);
const jkRpEmoteSpec* jkRoleplay_FindEmoteByName(const char* name);
const jkRpEmoteSpec* jkRoleplay_GetSpecForPose(int poseId);

/* Furniture name/template classification & Activate precedence helper */
jkRpFurnitureClass jkRoleplay_ClassifyFurnitureName(
    const char* modelName,
    const char* templateName,
    int isPathMover,
    int numFrames,
    int isCaptured
);
const char* jkRoleplay_GetFurnitureDisplayName(const char* modelName, const char* templateName, jkRpFurnitureClass furnClass);

/* Universal Geoset-0 Furniture Geometry Solver */
int jkRoleplay_AnalyzeFurnitureModel(
    const jkRpModelDesc* model,
    jkRpFurnitureClass furnClass,
    int hasLocalApproach,
    float localApproachX,
    float localApproachY,
    jkRpFurnitureGeom* outGeom
);

/* Slash command & console parser */
int jkRoleplay_ParseSlashCommand(const char* input, jkRpSlashParsed* outParsed);

/* Tabletop dice roller (deterministic RNG injectable for unit tests) */
typedef uint32_t (*jkRpRngFn)(void* ctx);
int jkRoleplay_RollDice(const char* expr, jkRpRngFn rngFn, void* rngCtx, jkRpDiceResult* outResult);
void jkRoleplay_FormatDiceResult(const char* actorName, const jkRpDiceResult* res, char* outBuf, size_t outSize);

/* Time-of-day parser & lighting solver */
int jkRoleplay_ParseTimeOfDay(const char* arg, jkRpTimePreset* outPreset);
void jkRoleplay_EvalTimeOfDay(float hour, jkRpTimePreset* outPreset);

/* Door lock table state machine */
void jkRoleplay_LockTableClear(jkRpDoorLockTable* table);
int jkRoleplay_LockTableIsLocked(const jkRpDoorLockTable* table, int thingIdx, uint32_t signature);
int jkRoleplay_LockTableSetLocked(jkRpDoorLockTable* table, int thingIdx, uint32_t signature, int locked, const char* ownerName);

/* Credit account state machine */
void jkRoleplay_CreditsInit(jkRpCreditAccount* acct, int initialBalance);
int jkRoleplay_CreditsAdd(jkRpCreditAccount* acct, int delta);
int jkRoleplay_CreditsTrySpend(jkRpCreditAccount* acct, int amount);

/* Seated gunplay & torso swivel helpers */
int jkRoleplay_IsSeatedGunWeapon(int weaponBin, int isHolstered, int isMots);
float jkRoleplay_ClampSeatedHeadYaw(float yawDeg);

/* Case-insensitive ASCII substring helper */
int jkRoleplay_StrContainsCaseInsensitive(const char* haystack, const char* needle);

#ifdef __cplusplus
}
#endif

#endif /* _GAMEPLAY_JKROLEPLAY_PURE_H */
