#include "jkRoleplayPure.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* =========================================================================
 * Pose & Emote Tables (Exact Shared Contract)
 * ========================================================================= */

static const char* const s_poseNames[JKRP_POSE_COUNT] = {
    "none",
    "sit",
    "sitground",
    "sleep",
    "meditate",
    "kneel",
    "lean",
    "dance",
    "surrender",
    "emote"
};

/* Emote IDs 1..15 */
static const jkRpEmoteSpec s_emoteSpecs[JKRP_EMOTE_MAX] = {
    /* 1: bow */
    { JKRP_EMOTE_BOW,       JKRP_POSE_EMOTE,     "bow",       "rp_bow.key",       "bows respectfully.",          4, 6, 0x28, 0, 0 },
    /* 2: wave */
    { JKRP_EMOTE_WAVE,      JKRP_POSE_EMOTE,     "wave",      "rp_wave.key",      "waves.",                      5, 7, 0x28, 1, 0 },
    /* 3: salute */
    { JKRP_EMOTE_SALUTE,    JKRP_POSE_EMOTE,     "salute",    "rp_salute.key",    "salutes sharply.",            5, 7, 0x28, 1, 0 },
    /* 4: drink */
    { JKRP_EMOTE_DRINK,     JKRP_POSE_EMOTE,     "drink",     "rp_drink.key",     "takes a drink.",              5, 7, 0x28, 1, 0 },
    /* 5: smoke */
    { JKRP_EMOTE_SMOKE,     JKRP_POSE_EMOTE,     "smoke",     "rp_smoke.key",     "takes a slow puff.",          5, 7, 0x28, 1, 0 },
    /* 6: cheer */
    { JKRP_EMOTE_CHEER,     JKRP_POSE_EMOTE,     "cheer",     "rp_cheer.key",     "cheers enthusiastically!",    5, 7, 0x28, 1, 0 },
    /* 7: clap */
    { JKRP_EMOTE_CLAP,      JKRP_POSE_EMOTE,     "clap",      "rp_clap.key",      "applauds.",                   5, 7, 0x28, 1, 0 },
    /* 8: dance */
    { JKRP_EMOTE_DANCE,     JKRP_POSE_DANCE,     "dance",     "rp_dance.key",     "starts dancing.",             4, 6, 0x00, 0, 1 },
    /* 9: meditate */
    { JKRP_EMOTE_MEDITATE,  JKRP_POSE_MEDITATE,  "meditate",  "rp_meditate.key",  "sits in deep meditation.",    4, 6, 0x00, 0, 1 },
    /* 10: kneel */
    { JKRP_EMOTE_KNEEL,     JKRP_POSE_KNEEL,     "kneel",     "rp_kneel.key",     "kneels.",                     4, 6, 0x04, 0, 1 },
    /* 11: lean */
    { JKRP_EMOTE_LEAN,      JKRP_POSE_LEAN,      "lean",      "rp_lean.key",      "leans casually.",             4, 6, 0x04, 0, 1 },
    /* 12: surrender */
    { JKRP_EMOTE_SURRENDER, JKRP_POSE_SURRENDER, "surrender", "rp_surrender.key", "raises both hands in surrender.", 4, 6, 0x04, 0, 1 },
    /* 13: sitground */
    { JKRP_EMOTE_SITGROUND, JKRP_POSE_SITGROUND, "sitground", "rp_sitground.key", "sits on the ground.",         4, 6, 0x04, 0, 1 },
    /* 14: sit */
    { JKRP_EMOTE_SIT,       JKRP_POSE_SIT,       "sit",       "rp_sit.key",       "sits down.",                  4, 6, 0x04, 0, 1 },
    /* 15: sleep */
    { JKRP_EMOTE_SLEEP,     JKRP_POSE_SLEEP,     "sleep",     "rp_sleep.key",     "lies down to sleep.",         4, 6, 0x04, 0, 1 }
};

static int str_eq_ci(const char* a, const char* b)
{
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

int jkRoleplay_StrContainsCaseInsensitive(const char* haystack, const char* needle)
{
    if (!haystack || !needle || !*needle) return 0;
    size_t nlen = strlen(needle);
    for (const char* p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

const char* jkRoleplay_GetPoseName(int poseId)
{
    if (poseId < 0 || poseId >= JKRP_POSE_COUNT) return "none";
    return s_poseNames[poseId];
}

int jkRoleplay_IsLockedPoseId(int poseId)
{
    return poseId >= JKRP_POSE_SIT && poseId <= JKRP_POSE_SURRENDER;
}

const jkRpEmoteSpec* jkRoleplay_GetEmoteSpec(int emoteId)
{
    if (emoteId < 1 || emoteId > JKRP_EMOTE_MAX) return NULL;
    return &s_emoteSpecs[emoteId - 1];
}

const jkRpEmoteSpec* jkRoleplay_FindEmoteByName(const char* name)
{
    if (!name || !*name) return NULL;
    for (int i = 0; i < JKRP_EMOTE_MAX; ++i) {
        if (str_eq_ci(name, s_emoteSpecs[i].name))
            return &s_emoteSpecs[i];
    }
    /* Friendly aliases */
    if (str_eq_ci(name, "lay") || str_eq_ci(name, "lie")) return jkRoleplay_GetEmoteSpec(JKRP_EMOTE_SLEEP);
    if (str_eq_ci(name, "applaud")) return jkRoleplay_GetEmoteSpec(JKRP_EMOTE_CLAP);
    if (str_eq_ci(name, "handsup")) return jkRoleplay_GetEmoteSpec(JKRP_EMOTE_SURRENDER);
    if (str_eq_ci(name, "med")) return jkRoleplay_GetEmoteSpec(JKRP_EMOTE_MEDITATE);
    return NULL;
}

const jkRpEmoteSpec* jkRoleplay_GetSpecForPose(int poseId)
{
    for (int i = 0; i < JKRP_EMOTE_MAX; ++i) {
        if ((int)s_emoteSpecs[i].poseId == poseId && s_emoteSpecs[i].isLockedPose)
            return &s_emoteSpecs[i];
    }
    return NULL;
}

/* =========================================================================
 * Furniture Classification & Precedence
 * ========================================================================= */

static int matches_any(const char* a, const char* b, const char* const* list, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if ((a && jkRoleplay_StrContainsCaseInsensitive(a, list[i])) ||
            (b && jkRoleplay_StrContainsCaseInsensitive(b, list[i]))) {
            return 1;
        }
    }
    return 0;
}

jkRpFurnitureClass jkRoleplay_ClassifyFurnitureName(
    const char* modelName,
    const char* templateName,
    int isPathMover,
    int numFrames,
    int isCaptured
)
{
    /* Static JKDF2 _decor/_structure furniture templates inherit move=path (SITH_MT_PATH)
     * with 0 path frames! Real doors, elevators, and Drazen secret bed #79 have numFrames > 0. */
    (void)isPathMover;
    if (numFrames > 0)
        return JKRP_FURN_NONE;

    if ((!modelName || !*modelName) && (!templateName || !*templateName))
        return JKRP_FURN_NONE;

    /* Explicit exclusions (props/NPCs/architecture that must never be sat on) */
    static const char* const kExclusions[] = {
        "sunbathr", "sunbather",
        "table", "desk", "crate",
        "door", "elev", "switch", "panel",
        "console", "arcade", "mach", "turret",
        "weight", "piano", "dresser", "lamp"
    };
    if (matches_any(modelName, templateName, kExclusions, sizeof(kExclusions) / sizeof(kExclusions[0])))
        return JKRP_FURN_NONE;

    /* Special toilet class: allowed even when SITH_TF_CAPTURED (wavcons.cog flush on stand-up!) */
    static const char* const kToilets[] = {
        "toilet", "soundpot", "shitter"
    };
    if (matches_any(modelName, templateName, kToilets, sizeof(kToilets) / sizeof(kToilets[0])))
        return JKRP_FURN_TOILET;

    /* Non-toilet captured things must be left to their map COG */
    if (isCaptured)
        return JKRP_FURN_NONE;

    /* Beds */
    static const char* const kBeds[] = {
        "bed", "cot", "bunk", "futon", "mattr"
    };
    if (matches_any(modelName, templateName, kBeds, sizeof(kBeds) / sizeof(kBeds[0])))
        return JKRP_FURN_BED;

    /* Seats */
    static const char* const kSeats[] = {
        "chair", "chr", "stool", "bench", "sofa", "couch",
        "throne", "pew", "reclin", "bleach", "seat"
    };
    if (matches_any(modelName, templateName, kSeats, sizeof(kSeats) / sizeof(kSeats[0])))
        return JKRP_FURN_SEAT;

    return JKRP_FURN_NONE;
}

const char* jkRoleplay_GetFurnitureDisplayName(const char* modelName, const char* templateName, jkRpFurnitureClass furnClass)
{
    if (furnClass == JKRP_FURN_TOILET) return "Toilet";
    if (furnClass == JKRP_FURN_BED) {
        if ((modelName && jkRoleplay_StrContainsCaseInsensitive(modelName, "cot")) ||
            (templateName && jkRoleplay_StrContainsCaseInsensitive(templateName, "cot")))
            return "Cot";
        if ((modelName && jkRoleplay_StrContainsCaseInsensitive(modelName, "bunk")) ||
            (templateName && jkRoleplay_StrContainsCaseInsensitive(templateName, "bunk")))
            return "Bunk";
        return "Bed";
    }
    if (furnClass == JKRP_FURN_SEAT) {
        if ((modelName && jkRoleplay_StrContainsCaseInsensitive(modelName, "sofa")) ||
            (templateName && jkRoleplay_StrContainsCaseInsensitive(templateName, "sofa")))
            return "Sofa";
        if ((modelName && jkRoleplay_StrContainsCaseInsensitive(modelName, "couch")) ||
            (templateName && jkRoleplay_StrContainsCaseInsensitive(templateName, "couch")))
            return "Couch";
        if ((modelName && jkRoleplay_StrContainsCaseInsensitive(modelName, "bench")) ||
            (templateName && jkRoleplay_StrContainsCaseInsensitive(templateName, "bench")))
            return "Bench";
        if ((modelName && jkRoleplay_StrContainsCaseInsensitive(modelName, "stool")) ||
            (templateName && jkRoleplay_StrContainsCaseInsensitive(templateName, "stool")))
            return "Barstool";
        if ((modelName && jkRoleplay_StrContainsCaseInsensitive(modelName, "throne")) ||
            (templateName && jkRoleplay_StrContainsCaseInsensitive(templateName, "throne")))
            return "Throne";
        if ((modelName && jkRoleplay_StrContainsCaseInsensitive(modelName, "bleach")) ||
            (templateName && jkRoleplay_StrContainsCaseInsensitive(templateName, "bleach")))
            return "Bleachers";
        return "Chair";
    }
    return "Ledge";
}

/* =========================================================================
 * Universal Geoset-0 Furniture Geometry Solver
 * ========================================================================= */

typedef struct jkRpMat34 {
    jkRpVec3 rvec;
    jkRpVec3 lvec;
    jkRpVec3 uvec;
    jkRpVec3 scale;
} jkRpMat34;

/* Exact match for Sith rdMatrix_BuildRotate34 (pitch=X, yaw=Z, roll=Y, row-vector basis) */
static void rp_build_rot34(jkRpMat34* m, jkRpVec3 rotDeg, jkRpVec3 pos)
{
    double p = (double)rotDeg.x * (M_PI / 180.0);
    double y = (double)rotDeg.y * (M_PI / 180.0);
    double r = (double)rotDeg.z * (M_PI / 180.0);

    double sp = sin(p), cp = cos(p);
    double sy = sin(y), cy = cos(y);
    double sr = sin(r), cr = cos(r);

    m->rvec.x = (float)(cy * cr - sy * sp * sr);
    m->rvec.y = (float)(sy * cr + cy * sp * sr);
    m->rvec.z = (float)(-cp * sr);

    m->lvec.x = (float)(-sy * cp);
    m->lvec.y = (float)(cy * cp);
    m->lvec.z = (float)(sp);

    m->uvec.x = (float)(cy * sr + sy * sp * cr);
    m->uvec.y = (float)(sy * sr - cy * sp * cr);
    m->uvec.z = (float)(cp * cr);

    m->scale = pos;
}

static jkRpVec3 rp_xform_vec(const jkRpMat34* m, jkRpVec3 v)
{
    jkRpVec3 out;
    out.x = v.x * m->rvec.x + v.y * m->lvec.x + v.z * m->uvec.x;
    out.y = v.x * m->rvec.y + v.y * m->lvec.y + v.z * m->uvec.y;
    out.z = v.x * m->rvec.z + v.y * m->lvec.z + v.z * m->uvec.z;
    return out;
}

static jkRpVec3 rp_xform_pt(const jkRpMat34* m, jkRpVec3 v)
{
    jkRpVec3 out = rp_xform_vec(m, v);
    out.x += m->scale.x;
    out.y += m->scale.y;
    out.z += m->scale.z;
    return out;
}

/* parent * local (applying local first, then parent) */
static jkRpMat34 rp_mul_parent_local(const jkRpMat34* parent, const jkRpMat34* local)
{
    jkRpMat34 out;
    out.rvec = rp_xform_vec(parent, local->rvec);
    out.lvec = rp_xform_vec(parent, local->lvec);
    out.uvec = rp_xform_vec(parent, local->uvec);
    out.scale = rp_xform_pt(parent, local->scale);
    return out;
}

static void rp_compute_node_xform(
    const jkRpModelDesc* model,
    int idx,
    jkRpMat34* xforms,
    unsigned char* state /* 0=unvisited, 1=visiting, 2=done */
)
{
    if (idx < 0 || idx >= model->numNodes) return;
    if (state[idx] == 2) return;
    if (state[idx] == 1) {
        /* Cycle guard */
        rp_build_rot34(&xforms[idx], model->nodes[idx].rot, model->nodes[idx].pos);
        state[idx] = 2;
        return;
    }
    state[idx] = 1;

    jkRpMat34 local;
    rp_build_rot34(&local, model->nodes[idx].rot, model->nodes[idx].pos);

    int par = model->nodes[idx].parentIdx;
    if (par >= 0 && par < model->numNodes && par != idx) {
        rp_compute_node_xform(model, par, xforms, state);
        xforms[idx] = rp_mul_parent_local(&xforms[par], &local);
    } else {
        xforms[idx] = local;
    }
    state[idx] = 2;
}

#define JKRP_MAX_Z_BUCKETS 128

typedef struct jkRpZBucket {
    float zSum;
    float totalArea;
    float weightSum;
    float zRep;
} jkRpZBucket;

int jkRoleplay_AnalyzeFurnitureModel(
    const jkRpModelDesc* model,
    jkRpFurnitureClass furnClass,
    int hasLocalApproach,
    float localApproachX,
    float localApproachY,
    jkRpFurnitureGeom* outGeom
)
{
    if (!model || !outGeom || model->numMeshes <= 0 || !model->meshes)
        return 0;

    memset(outGeom, 0, sizeof(*outGeom));

    /* Build node transforms (if nodes present; otherwise synthesize identity nodes per mesh) */
    int useHierarchy = (model->numNodes > 0 && model->nodes != NULL);
    int nodeCount = useHierarchy ? model->numNodes : model->numMeshes;
    if (nodeCount <= 0 || nodeCount > 512)
        return 0;

    jkRpMat34* nodeXforms = (jkRpMat34*)calloc((size_t)nodeCount, sizeof(jkRpMat34));
    unsigned char* nodeState = (unsigned char*)calloc((size_t)nodeCount, sizeof(unsigned char));
    if (!nodeXforms || !nodeState) {
        free(nodeXforms);
        free(nodeState);
        return 0;
    }

    if (useHierarchy) {
        for (int i = 0; i < nodeCount; ++i) {
            rp_compute_node_xform(model, i, nodeXforms, nodeState);
        }
    } else {
        jkRpVec3 z = {0.0f, 0.0f, 0.0f};
        for (int i = 0; i < nodeCount; ++i) {
            rp_build_rot34(&nodeXforms[i], z, z);
        }
    }

    /* Pass 1: Compute exact Geoset-0 local AABB across all hierarchy-attached meshes */
    int anyVert = 0;
    float minX = 0.0f, maxX = 0.0f;
    float minY = 0.0f, maxY = 0.0f;
    float minZ = 0.0f, maxZ = 0.0f;

    for (int ni = 0; ni < nodeCount; ++ni) {
        int mid = useHierarchy ? model->nodes[ni].meshIdx : ni;
        if (mid < 0 || mid >= model->numMeshes) continue;
        const jkRpMeshDesc* mesh = &model->meshes[mid];
        if (!mesh->vertices || mesh->numVertices <= 0) continue;

        jkRpVec3 piv = useHierarchy ? model->nodes[ni].pivot : (jkRpVec3){0.0f, 0.0f, 0.0f};
        for (int vi = 0; vi < mesh->numVertices; ++vi) {
            jkRpVec3 pv;
            pv.x = mesh->vertices[vi].x + piv.x;
            pv.y = mesh->vertices[vi].y + piv.y;
            pv.z = mesh->vertices[vi].z + piv.z;
            jkRpVec3 pt = rp_xform_pt(&nodeXforms[ni], pv);
            if (!anyVert) {
                minX = maxX = pt.x;
                minY = maxY = pt.y;
                minZ = maxZ = pt.z;
                anyVert = 1;
            } else {
                if (pt.x < minX) minX = pt.x;
                if (pt.x > maxX) maxX = pt.x;
                if (pt.y < minY) minY = pt.y;
                if (pt.y > maxY) maxY = pt.y;
                if (pt.z < minZ) minZ = pt.z;
                if (pt.z > maxZ) maxZ = pt.z;
            }
        }
    }

    if (!anyVert) {
        free(nodeXforms);
        free(nodeState);
        return 0;
    }

    float width = maxX - minX;
    float depth = maxY - minY;
    float height = maxZ - minZ;
    float cx = 0.5f * (minX + maxX);
    float cy = 0.5f * (minY + maxY);

    /* Pass 2: Upper-35% vertex XY centroid -> backrest / headboard offset */
    float topCutoffZ = minZ + 0.65f * height;
    double topSumX = 0.0, topSumY = 0.0;
    int topCount = 0;

    for (int ni = 0; ni < nodeCount; ++ni) {
        int mid = useHierarchy ? model->nodes[ni].meshIdx : ni;
        if (mid < 0 || mid >= model->numMeshes) continue;
        const jkRpMeshDesc* mesh = &model->meshes[mid];
        if (!mesh->vertices || mesh->numVertices <= 0) continue;

        jkRpVec3 piv = useHierarchy ? model->nodes[ni].pivot : (jkRpVec3){0.0f, 0.0f, 0.0f};
        for (int vi = 0; vi < mesh->numVertices; ++vi) {
            jkRpVec3 pv;
            pv.x = mesh->vertices[vi].x + piv.x;
            pv.y = mesh->vertices[vi].y + piv.y;
            pv.z = mesh->vertices[vi].z + piv.z;
            jkRpVec3 pt = rp_xform_pt(&nodeXforms[ni], pv);
            if (pt.z > topCutoffZ) {
                topSumX += (double)pt.x;
                topSumY += (double)pt.y;
                ++topCount;
            }
        }
    }

    float bx = 0.0f, by = 0.0f;
    if (topCount > 0) {
        bx = (float)(topSumX / (double)topCount) - cx;
        by = (float)(topSumY / (double)topCount) - cy;
    }
    float backrestMag = hypotf(bx, by);
    int hasBackrest = (backrestMag >= 0.008f) ? 1 : 0;

    /* Pass 3: Upward-facing horizontal polygons (fn.z > 0.90) -> exact seatZ / mattressZ */
    float lowZ = minZ + 0.15f * height;
    float strictHighZ = hasBackrest ? (maxZ - 0.05f * height) : (maxZ + 0.002f);
    float relaxedHighZ = maxZ + 0.002f;

    jkRpZBucket strictBuckets[JKRP_MAX_Z_BUCKETS];
    int numStrictBuckets = 0;
    jkRpZBucket relaxedBuckets[JKRP_MAX_Z_BUCKETS];
    int numRelaxedBuckets = 0;

    for (int ni = 0; ni < nodeCount; ++ni) {
        int mid = useHierarchy ? model->nodes[ni].meshIdx : ni;
        if (mid < 0 || mid >= model->numMeshes) continue;
        const jkRpMeshDesc* mesh = &model->meshes[mid];
        if (!mesh->vertices || mesh->numVertices <= 0 || !mesh->faces || mesh->numFaces <= 0) continue;

        jkRpVec3 piv = useHierarchy ? model->nodes[ni].pivot : (jkRpVec3){0.0f, 0.0f, 0.0f};

        for (int fi = 0; fi < mesh->numFaces; ++fi) {
            const jkRpFaceDesc* face = &mesh->faces[fi];
            if (!face->vertexIndices || face->numVertices < 3) continue;

            int validFace = 1;
            double nx = 0.0, ny = 0.0, nz = 0.0;
            double zAvg = 0.0;

            for (int k = 0; k < face->numVertices; ++k) {
                int i1 = face->vertexIndices[k];
                int i2 = face->vertexIndices[(k + 1) % face->numVertices];
                if (i1 < 0 || i1 >= mesh->numVertices || i2 < 0 || i2 >= mesh->numVertices) {
                    validFace = 0;
                    break;
                }
                jkRpVec3 p1v = { mesh->vertices[i1].x + piv.x, mesh->vertices[i1].y + piv.y, mesh->vertices[i1].z + piv.z };
                jkRpVec3 p2v = { mesh->vertices[i2].x + piv.x, mesh->vertices[i2].y + piv.y, mesh->vertices[i2].z + piv.z };
                jkRpVec3 p1 = rp_xform_pt(&nodeXforms[ni], p1v);
                jkRpVec3 p2 = rp_xform_pt(&nodeXforms[ni], p2v);

                nx += (double)(p1.y - p2.y) * (double)(p1.z + p2.z);
                ny += (double)(p1.z - p2.z) * (double)(p1.x + p2.x);
                nz += (double)(p1.x - p2.x) * (double)(p1.y + p2.y);
                zAvg += (double)p1.z;
            }
            if (!validFace) continue;

            double mag = sqrt(nx * nx + ny * ny + nz * nz);
            if (mag < 1e-9) continue;
            float area = (float)(0.5 * mag);
            float avgZ = (float)(zAvg / (double)face->numVertices);

            float nzNorm;
            if (face->hasNormal) {
                jkRpVec3 fn = rp_xform_vec(&nodeXforms[ni], face->normal);
                float fmag = sqrtf(fn.x * fn.x + fn.y * fn.y + fn.z * fn.z);
                nzNorm = (fmag > 1e-6f) ? (fn.z / fmag) : (float)(nz / mag);
            } else {
                nzNorm = (float)(nz / mag);
            }

            if (nzNorm <= 0.90f) continue;

            /* Merge into Z buckets within 0.004 JKU so triangulated/split cushions sum properly */
            if (avgZ >= lowZ && avgZ <= strictHighZ) {
                int found = -1;
                for (int bi = 0; bi < numStrictBuckets; ++bi) {
                    if (fabsf(strictBuckets[bi].zRep - avgZ) <= 0.004f) {
                        found = bi;
                        break;
                    }
                }
                if (found >= 0) {
                    strictBuckets[found].zSum += avgZ * area;
                    strictBuckets[found].totalArea += area;
                    strictBuckets[found].weightSum += area;
                    strictBuckets[found].zRep = strictBuckets[found].zSum / strictBuckets[found].weightSum;
                } else if (numStrictBuckets < JKRP_MAX_Z_BUCKETS) {
                    strictBuckets[numStrictBuckets].zSum = avgZ * area;
                    strictBuckets[numStrictBuckets].totalArea = area;
                    strictBuckets[numStrictBuckets].weightSum = area;
                    strictBuckets[numStrictBuckets].zRep = avgZ;
                    ++numStrictBuckets;
                }
            }

            if (avgZ >= lowZ && avgZ <= relaxedHighZ) {
                int found = -1;
                for (int bi = 0; bi < numRelaxedBuckets; ++bi) {
                    if (fabsf(relaxedBuckets[bi].zRep - avgZ) <= 0.004f) {
                        found = bi;
                        break;
                    }
                }
                if (found >= 0) {
                    relaxedBuckets[found].zSum += avgZ * area;
                    relaxedBuckets[found].totalArea += area;
                    relaxedBuckets[found].weightSum += area;
                    relaxedBuckets[found].zRep = relaxedBuckets[found].zSum / relaxedBuckets[found].weightSum;
                } else if (numRelaxedBuckets < JKRP_MAX_Z_BUCKETS) {
                    relaxedBuckets[numRelaxedBuckets].zSum = avgZ * area;
                    relaxedBuckets[numRelaxedBuckets].totalArea = area;
                    relaxedBuckets[numRelaxedBuckets].weightSum = area;
                    relaxedBuckets[numRelaxedBuckets].zRep = avgZ;
                    ++numRelaxedBuckets;
                }
            }
        }
    }

    float bestSeatZ = minZ + 0.45f * height;
    float bestArea = 0.0f;

    const jkRpZBucket* chosenBuckets = (numStrictBuckets > 0) ? strictBuckets : relaxedBuckets;
    int chosenCount = (numStrictBuckets > 0) ? numStrictBuckets : numRelaxedBuckets;
    for (int bi = 0; bi < chosenCount; ++bi) {
        if (chosenBuckets[bi].totalArea > bestArea) {
            bestArea = chosenBuckets[bi].totalArea;
            bestSeatZ = chosenBuckets[bi].zRep;
        }
    }

    /* Multi-seat & seat XY placement */
    int longAxisIsX = (width >= depth) ? 1 : 0;
    float longLen = longAxisIsX ? width : depth;
    int isMultiSeat = (furnClass != JKRP_FURN_BED && longLen > 0.22f) ? 1 : 0;

    float seatX = cx;
    float seatY = cy;
    if (isMultiSeat && hasLocalApproach) {
        if (longAxisIsX) {
            float lo = minX + 0.05f;
            float hi = maxX - 0.05f;
            if (lo < hi) {
                seatX = localApproachX;
                if (seatX < lo) seatX = lo;
                if (seatX > hi) seatX = hi;
            }
        } else {
            float lo = minY + 0.05f;
            float hi = maxY - 0.05f;
            if (lo < hi) {
                seatY = localApproachY;
                if (seatY < lo) seatY = lo;
                if (seatY > hi) seatY = hi;
            }
        }
    }

    /* Facing direction (seats/toilets face -(bx,by); beds put head toward +(bx,by)) */
    float faceX = 0.0f;
    float faceY = -1.0f;
    int preserveFacing = 0;

    if (hasBackrest) {
        float invMag = 1.0f / backrestMag;
        if (furnClass == JKRP_FURN_BED) {
            /* rp_sleep.key has head at +Y and feet at -Y -> align +Y (lvec) toward pillow +(bx,by) */
            faceX = bx * invMag;
            faceY = by * invMag;
        } else {
            /* Chairs, sofas, couches, toilets -> face away from backrest/tank -(bx,by) */
            faceX = -bx * invMag;
            faceY = -by * invMag;
        }
    } else if (furnClass == JKRP_FURN_BED) {
        /* Symmetric bed without raised pillow: align head along long axis */
        if (longAxisIsX) {
            faceX = 1.0f;
            faceY = 0.0f;
        } else {
            faceX = 0.0f;
            faceY = 1.0f;
        }
    } else if (fabsf(width - depth) > 0.05f) {
        /* Elongated backless bench: face perpendicular to long axis toward player's approach side */
        if (longAxisIsX) {
            float dy = hasLocalApproach ? (localApproachY - cy) : -1.0f;
            faceX = 0.0f;
            faceY = (dy >= 0.0f) ? 1.0f : -1.0f;
        } else {
            float dx = hasLocalApproach ? (localApproachX - cx) : 1.0f;
            faceX = (dx >= 0.0f) ? 1.0f : -1.0f;
            faceY = 0.0f;
        }
    } else {
        /* Symmetric round/square barstool: preserve player's facing direction */
        preserveFacing = 1;
        if (hasLocalApproach) {
            float dx = localApproachX - cx;
            float dy = localApproachY - cy;
            float d = hypotf(dx, dy);
            if (d > 1e-4f) {
                faceX = dx / d;
                faceY = dy / d;
            }
        }
    }

    /* Deep sofa/couch/armchair knee clearance: shift hips forward toward front cushion edge
     * so seated shins/boots hang cleanly in front of the cushion instead of tucking into it. */
    if (furnClass == JKRP_FURN_SEAT && hasBackrest) {
        float seatDepth = fabsf(faceX) * width + fabsf(faceY) * depth;
        if (seatDepth > 0.11f) {
            float fwdShift = 0.5f * seatDepth - 0.038f;
            if (fwdShift < 0.0f) fwdShift = 0.0f;
            if (fwdShift > 0.055f) fwdShift = 0.055f;
            seatX += faceX * fwdShift;
            seatY += faceY * fwdShift;
            if (width > 0.06f) {
                if (seatX < minX + 0.025f) seatX = minX + 0.025f;
                if (seatX > maxX - 0.025f) seatX = maxX - 0.025f;
            }
            if (depth > 0.06f) {
                if (seatY < minY + 0.025f) seatY = minY + 0.025f;
                if (seatY > maxY - 0.025f) seatY = maxY - 0.025f;
            }
        }
    }

    outGeom->valid = 1;
    outGeom->minX = minX;
    outGeom->maxX = maxX;
    outGeom->minY = minY;
    outGeom->maxY = maxY;
    outGeom->minZ = minZ;
    outGeom->maxZ = maxZ;
    outGeom->width = width;
    outGeom->depth = depth;
    outGeom->height = height;
    outGeom->centerX = cx;
    outGeom->centerY = cy;
    outGeom->seatZ = bestSeatZ;
    outGeom->seatArea = bestArea;
    outGeom->backrestOffsetX = bx;
    outGeom->backrestOffsetY = by;
    outGeom->backrestMag = backrestMag;
    outGeom->hasBackrest = hasBackrest;
    outGeom->isMultiSeat = isMultiSeat;
    outGeom->longAxisIsX = longAxisIsX;
    outGeom->localSeatX = seatX;
    outGeom->localSeatY = seatY;
    outGeom->localFaceX = faceX;
    outGeom->localFaceY = faceY;
    outGeom->preservePlayerFacing = preserveFacing;

    free(nodeXforms);
    free(nodeState);
    return 1;
}

/* =========================================================================
 * Slash-Command Parser
 * ========================================================================= */

int jkRoleplay_ParseSlashCommand(const char* input, jkRpSlashParsed* outParsed)
{
    if (!input || !outParsed) return 0;
    memset(outParsed, 0, sizeof(*outParsed));

    while (*input && isspace((unsigned char)*input)) ++input;
    if (*input != '/') return 0;
    ++input; /* consume '/' */

    /* Extract verb */
    size_t vlen = 0;
    while (*input && !isspace((unsigned char)*input)) {
        if (vlen + 1 < sizeof(outParsed->verb)) {
            outParsed->verb[vlen++] = (char)tolower((unsigned char)*input);
        }
        ++input;
    }
    outParsed->verb[vlen] = '\0';
    if (vlen == 0) return 0;

    /* Skip whitespace before args and trim trailing whitespace */
    while (*input && isspace((unsigned char)*input)) ++input;
    size_t alen = strlen(input);
    while (alen > 0 && isspace((unsigned char)input[alen - 1])) --alen;
    if (alen >= sizeof(outParsed->args))
        alen = sizeof(outParsed->args) - 1;
    memcpy(outParsed->args, input, alen);
    outParsed->args[alen] = '\0';

    const char* v = outParsed->verb;

    if (strcmp(v, "sit") == 0)              { outParsed->cmdId = JKRP_CMD_SIT; return 1; }
    if (strcmp(v, "sitground") == 0)        { outParsed->cmdId = JKRP_CMD_SITGROUND; return 1; }
    if (strcmp(v, "sleep") == 0 || strcmp(v, "lay") == 0 || strcmp(v, "lie") == 0)
                                            { outParsed->cmdId = JKRP_CMD_SLEEP; return 1; }
    if (strcmp(v, "stand") == 0 || strcmp(v, "standup") == 0)
                                            { outParsed->cmdId = JKRP_CMD_STAND; return 1; }
    if (strcmp(v, "emote") == 0 || strcmp(v, "e") == 0)
                                            { outParsed->cmdId = JKRP_CMD_EMOTE; return 1; }
    if (strcmp(v, "me") == 0)               { outParsed->cmdId = JKRP_CMD_ME; return 1; }
    if (strcmp(v, "ooc") == 0)              { outParsed->cmdId = JKRP_CMD_OOC; return 1; }
    if (strcmp(v, "say") == 0)              { outParsed->cmdId = JKRP_CMD_SAY; return 1; }
    if (strcmp(v, "w") == 0 || strcmp(v, "whisper") == 0)
                                            { outParsed->cmdId = JKRP_CMD_WHISPER; return 1; }
    if (strcmp(v, "shout") == 0 || strcmp(v, "yell") == 0)
                                            { outParsed->cmdId = JKRP_CMD_SHOUT; return 1; }
    if (strcmp(v, "pa") == 0)               { outParsed->cmdId = JKRP_CMD_PA; return 1; }
    if (strcmp(v, "roll") == 0)             { outParsed->cmdId = JKRP_CMD_ROLL; return 1; }
    if (strcmp(v, "rpname") == 0 || strcmp(v, "nick") == 0)
                                            { outParsed->cmdId = JKRP_CMD_RPNAME; return 1; }
    if (strcmp(v, "rptitle") == 0)          { outParsed->cmdId = JKRP_CMD_RPTITLE; return 1; }
    if (strcmp(v, "walk") == 0)             { outParsed->cmdId = JKRP_CMD_WALK; return 1; }
    if (strcmp(v, "holster") == 0)          { outParsed->cmdId = JKRP_CMD_HOLSTER; return 1; }
    if (strcmp(v, "peace") == 0)            { outParsed->cmdId = JKRP_CMD_PEACE; return 1; }
    if (strcmp(v, "cam") == 0 || strcmp(v, "orbit") == 0)
                                            { outParsed->cmdId = JKRP_CMD_CAM; return 1; }
    if (strcmp(v, "photo") == 0)            { outParsed->cmdId = JKRP_CMD_PHOTO; return 1; }
    if (strcmp(v, "lock") == 0)             { outParsed->cmdId = JKRP_CMD_LOCK; return 1; }
    if (strcmp(v, "unlock") == 0)           { outParsed->cmdId = JKRP_CMD_UNLOCK; return 1; }
    if (strcmp(v, "knock") == 0)            { outParsed->cmdId = JKRP_CMD_KNOCK; return 1; }
    if (strcmp(v, "skin") == 0)             { outParsed->cmdId = JKRP_CMD_SKIN; return 1; }
    if (strcmp(v, "credits") == 0)          { outParsed->cmdId = JKRP_CMD_CREDITS; return 1; }
    if (strcmp(v, "pay") == 0)              { outParsed->cmdId = JKRP_CMD_PAY; return 1; }
    if (strcmp(v, "givecredits") == 0)      { outParsed->cmdId = JKRP_CMD_GIVECREDITS; return 1; }
    if (strcmp(v, "time") == 0)             { outParsed->cmdId = JKRP_CMD_TIME; return 1; }
    if (strcmp(v, "spawnprop") == 0)        { outParsed->cmdId = JKRP_CMD_SPAWNPROP; return 1; }
    if (strcmp(v, "delprop") == 0)          { outParsed->cmdId = JKRP_CMD_DELPROP; return 1; }
    if (strcmp(v, "rpbinds") == 0)          { outParsed->cmdId = JKRP_CMD_RPBINDS; return 1; }
    if (strcmp(v, "rphelp") == 0 || strcmp(v, "help") == 0)
                                            { outParsed->cmdId = JKRP_CMD_RPHELP; return 1; }

    /* Emote shortcuts (/bow, /wave, /salute, /drink, /smoke, /cheer, /clap, /dance, /meditate, /kneel, /lean, /surrender) */
    const jkRpEmoteSpec* spec = jkRoleplay_FindEmoteByName(v);
    if (spec) {
        outParsed->cmdId = JKRP_CMD_EMOTE;
        outParsed->shortcutEmote = spec->emoteId;
        return 1;
    }

    outParsed->cmdId = JKRP_CMD_UNKNOWN;
    return 1;
}

/* =========================================================================
 * Dice Roller
 * ========================================================================= */

static uint32_t default_rng(void* ctx)
{
    (void)ctx;
    return (uint32_t)rand();
}

int jkRoleplay_RollDice(const char* expr, jkRpRngFn rngFn, void* rngCtx, jkRpDiceResult* outResult)
{
    if (!outResult) return 0;
    memset(outResult, 0, sizeof(*outResult));
    if (!rngFn) rngFn = default_rng;

    int numDice = 1;
    int numSides = 20;
    int modifier = 0;

    if (expr) {
        while (*expr && isspace((unsigned char)*expr)) ++expr;
    }

    if (expr && *expr) {
        const char* dPos = NULL;
        for (const char* p = expr; *p; ++p) {
            if (*p == 'd' || *p == 'D') {
                dPos = p;
                break;
            }
        }

        if (!dPos) {
            /* Plain integer N -> 1dN */
            char* end = NULL;
            long val = strtol(expr, &end, 10);
            if (end == expr || (*end && !isspace((unsigned char)*end)))
                return 0;
            if (val < 2 || val > 1000) return 0;
            numDice = 1;
            numSides = (int)val;
        } else {
            if (dPos == expr) {
                numDice = 1;
            } else {
                char* end = NULL;
                long n = strtol(expr, &end, 10);
                if (end != dPos || n < 1 || n > 20) return 0;
                numDice = (int)n;
            }
            char* endSides = NULL;
            long sides = strtol(dPos + 1, &endSides, 10);
            if (endSides == dPos + 1 || sides < 2 || sides > 1000) return 0;
            numSides = (int)sides;

            if (*endSides == '+' || *endSides == '-') {
                char* endMod = NULL;
                long mod = strtol(endSides, &endMod, 10);
                if (endMod == endSides || (*endMod && !isspace((unsigned char)*endMod)))
                    return 0;
                if (mod < -1000 || mod > 1000) return 0;
                modifier = (int)mod;
            } else if (*endSides && !isspace((unsigned char)*endSides)) {
                return 0;
            }
        }
    }

    int sum = 0;
    for (int i = 0; i < numDice; ++i) {
        int r = (int)(rngFn(rngCtx) % (uint32_t)numSides) + 1;
        outResult->rolls[i] = r;
        sum += r;
    }

    outResult->valid = 1;
    outResult->numDice = numDice;
    outResult->numSides = numSides;
    outResult->modifier = modifier;
    outResult->total = sum + modifier;
    return 1;
}

void jkRoleplay_FormatDiceResult(const char* actorName, const jkRpDiceResult* res, char* outBuf, size_t outSize)
{
    if (!outBuf || outSize == 0) return;
    if (!res || !res->valid) {
        snprintf(outBuf, outSize, "Invalid roll expression. Use /roll, /roll 100, or /roll 2d6.");
        return;
    }
    const char* name = (actorName && *actorName) ? actorName : "Kyle";
    char modStr[24] = "";
    if (res->modifier > 0) snprintf(modStr, sizeof(modStr), "+%d", res->modifier);
    else if (res->modifier < 0) snprintf(modStr, sizeof(modStr), "%d", res->modifier);

    if (res->numDice == 1 && res->modifier == 0) {
        snprintf(outBuf, outSize, "* %s rolls 1d%d: %d *", name, res->numSides, res->total);
        return;
    }

    char diceList[128] = "";
    size_t pos = 0;
    for (int i = 0; i < res->numDice; ++i) {
        int written = snprintf(diceList + pos, sizeof(diceList) - pos, "%s%d", (i == 0) ? "" : "+", res->rolls[i]);
        if (written < 0 || (size_t)written >= sizeof(diceList) - pos) break;
        pos += (size_t)written;
    }

    snprintf(outBuf, outSize, "* %s rolls %dd%d%s: [%s]%s = %d *",
             name, res->numDice, res->numSides, modStr, diceList, modStr, res->total);
}

/* =========================================================================
 * Time of Day Lighting Solver
 * ========================================================================= */

static float rp_lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

void jkRoleplay_EvalTimeOfDay(float hour, jkRpTimePreset* outPreset)
{
    if (!outPreset) return;
    memset(outPreset, 0, sizeof(*outPreset));

    while (hour < 0.0f) hour += 24.0f;
    while (hour >= 24.0f) hour -= 24.0f;

    outPreset->valid = 1;
    outPreset->isReset = 0;
    outPreset->hour = hour;

    /* Smooth piecewise diurnal curve:
     * 0..5   : Deep Night (cool moonlight)
     * 5..8   : Dawn (warm rose/gold sunrise)
     * 8..16  : Day (neutral bright daylight)
     * 16..20 : Dusk (warm amber sunset into twilight)
     * 20..24 : Night (cool moonlight)
     */
    if (hour >= 5.0f && hour < 8.0f) {
        float t = (hour - 5.0f) / 3.0f;
        outPreset->ambientScale = rp_lerpf(0.28f, 1.00f, t);
        outPreset->ambientFloor = rp_lerpf(0.14f, 0.00f, t);
        outPreset->surfaceExtraDelta = rp_lerpf(-0.42f, 0.00f, t);
        outPreset->tintR = rp_lerpf(0.02f, 0.08f, sinf(t * (float)M_PI));
        outPreset->tintG = rp_lerpf(0.04f, 0.04f, t) * (1.0f - 0.5f * t);
        outPreset->tintB = rp_lerpf(0.15f, 0.00f, t);
        outPreset->label = "Dawn";
    } else if (hour >= 8.0f && hour < 16.0f) {
        outPreset->ambientScale = 1.00f;
        outPreset->ambientFloor = 0.00f;
        outPreset->surfaceExtraDelta = 0.00f;
        outPreset->tintR = 0.00f;
        outPreset->tintG = 0.00f;
        outPreset->tintB = 0.00f;
        outPreset->label = "Day";
    } else if (hour >= 16.0f && hour < 20.0f) {
        float t = (hour - 16.0f) / 4.0f;
        float glow = sinf(t * (float)M_PI);
        outPreset->ambientScale = rp_lerpf(1.00f, 0.28f, t);
        outPreset->ambientFloor = rp_lerpf(0.00f, 0.14f, t);
        outPreset->surfaceExtraDelta = rp_lerpf(0.00f, -0.42f, t);
        outPreset->tintR = 0.12f * glow + 0.02f * t;
        outPreset->tintG = 0.05f * glow + 0.04f * t;
        outPreset->tintB = 0.15f * t;
        outPreset->label = "Dusk";
    } else {
        outPreset->ambientScale = 0.28f;
        outPreset->ambientFloor = 0.14f;
        outPreset->surfaceExtraDelta = -0.42f;
        outPreset->tintR = 0.02f;
        outPreset->tintG = 0.04f;
        outPreset->tintB = 0.15f;
        outPreset->label = "Night";
    }
}

int jkRoleplay_ParseTimeOfDay(const char* arg, jkRpTimePreset* outPreset)
{
    if (!arg || !outPreset) return 0;
    memset(outPreset, 0, sizeof(*outPreset));

    while (*arg && isspace((unsigned char)*arg)) ++arg;
    if (!*arg) return 0;

    if (str_eq_ci(arg, "reset") || str_eq_ci(arg, "default") || str_eq_ci(arg, "off")) {
        outPreset->valid = 1;
        outPreset->isReset = 1;
        outPreset->hour = -1.0f;
        outPreset->ambientScale = 1.0f;
        outPreset->label = "Default";
        return 1;
    }
    if (str_eq_ci(arg, "dawn") || str_eq_ci(arg, "morning") || str_eq_ci(arg, "sunrise")) {
        jkRoleplay_EvalTimeOfDay(6.5f, outPreset);
        return 1;
    }
    if (str_eq_ci(arg, "day") || str_eq_ci(arg, "noon")) {
        jkRoleplay_EvalTimeOfDay(12.0f, outPreset);
        return 1;
    }
    if (str_eq_ci(arg, "dusk") || str_eq_ci(arg, "sunset") || str_eq_ci(arg, "evening")) {
        jkRoleplay_EvalTimeOfDay(18.0f, outPreset);
        return 1;
    }
    if (str_eq_ci(arg, "night") || str_eq_ci(arg, "midnight")) {
        jkRoleplay_EvalTimeOfDay(23.0f, outPreset);
        return 1;
    }

    char* end = NULL;
    float hour = strtof(arg, &end);
    if (end == arg || !isfinite(hour)) return 0;
    while (*end && isspace((unsigned char)*end)) ++end;
    if (*end != '\0') return 0;

    if (hour < 0.0f) {
        outPreset->valid = 1;
        outPreset->isReset = 1;
        outPreset->hour = -1.0f;
        outPreset->ambientScale = 1.0f;
        outPreset->label = "Default";
        return 1;
    }
    if (hour > 24.0f) return 0;

    jkRoleplay_EvalTimeOfDay(hour, outPreset);
    return 1;
}

/* =========================================================================
 * Door Lock Table & Credit Account State Machines
 * ========================================================================= */

void jkRoleplay_LockTableClear(jkRpDoorLockTable* table)
{
    if (!table) return;
    memset(table, 0, sizeof(*table));
}

int jkRoleplay_LockTableIsLocked(const jkRpDoorLockTable* table, int thingIdx, uint32_t signature)
{
    if (!table || thingIdx < 0) return 0;
    for (int i = 0; i < JKRP_MAX_LOCKED_DOORS; ++i) {
        if (table->entries[i].inUse &&
            table->entries[i].thingIdx == thingIdx &&
            table->entries[i].signature == signature) {
            return 1;
        }
    }
    return 0;
}

int jkRoleplay_LockTableSetLocked(jkRpDoorLockTable* table, int thingIdx, uint32_t signature, int locked, const char* ownerName)
{
    if (!table || thingIdx < 0) return 0;
    int freeSlot = -1;
    for (int i = 0; i < JKRP_MAX_LOCKED_DOORS; ++i) {
        if (table->entries[i].inUse &&
            table->entries[i].thingIdx == thingIdx &&
            table->entries[i].signature == signature) {
            if (!locked) {
                memset(&table->entries[i], 0, sizeof(table->entries[i]));
                return 1;
            }
            if (ownerName) {
                snprintf(table->entries[i].ownerName, sizeof(table->entries[i].ownerName), "%s", ownerName);
            }
            return 1;
        }
        if (!table->entries[i].inUse && freeSlot < 0) {
            freeSlot = i;
        }
    }
    if (!locked) return 0;
    if (freeSlot < 0) return 0;
    table->entries[freeSlot].inUse = 1;
    table->entries[freeSlot].thingIdx = thingIdx;
    table->entries[freeSlot].signature = signature;
    snprintf(table->entries[freeSlot].ownerName, sizeof(table->entries[freeSlot].ownerName),
             "%s", (ownerName && *ownerName) ? ownerName : "Kyle");
    return 1;
}

void jkRoleplay_CreditsInit(jkRpCreditAccount* acct, int initialBalance)
{
    if (!acct) return;
    acct->balance = (initialBalance < 0) ? 0 : initialBalance;
}

int jkRoleplay_CreditsAdd(jkRpCreditAccount* acct, int delta)
{
    if (!acct) return 0;
    int64_t next = (int64_t)acct->balance + (int64_t)delta;
    if (next < 0) next = 0;
    if (next > 999999999LL) next = 999999999LL;
    acct->balance = (int)next;
    return acct->balance;
}

int jkRoleplay_CreditsTrySpend(jkRpCreditAccount* acct, int amount)
{
    if (!acct || amount <= 0) return 0;
    if (acct->balance < amount) return 0;
    acct->balance -= amount;
    return 1;
}

int jkRoleplay_IsSeatedGunWeapon(int weaponBin, int isHolstered, int isMots)
{
    if (isHolstered) return 0;
    if (isMots) {
        /* MotS: 121 = Fists, 131 = Lightsaber, 135 = Tusken Prod (melee), rest of 122..140 = ranged/guns */
        if (weaponBin >= 120) {
            return (weaponBin >= 122 && weaponBin <= 140 && weaponBin != 131 && weaponBin != 135) ? 1 : 0;
        }
    }
    /* JK1: 1 = Fists, 10 = Lightsaber, 2..9 = Bryar Pistol through Concussion Rifle */
    return (weaponBin >= 2 && weaponBin != 10) ? 1 : 0;
}

float jkRoleplay_ClampSeatedHeadYaw(float yawDeg)
{
    if (yawDeg < -JKRP_SEATED_HEAD_YAW_MAX) return -JKRP_SEATED_HEAD_YAW_MAX;
    if (yawDeg >  JKRP_SEATED_HEAD_YAW_MAX) return  JKRP_SEATED_HEAD_YAW_MAX;
    return yawDeg;
}
