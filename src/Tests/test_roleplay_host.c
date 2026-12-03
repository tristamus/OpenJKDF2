#include "Gameplay/jkRoleplayPure.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

#define CHECK_NEAR(actual, expected, eps) do { \
    float _a = (actual), _e = (expected), _eps = (eps); \
    if (fabsf(_a - _e) > _eps) { \
        fprintf(stderr, "FAIL %s:%d: %s = %.6f, expected %.6f (eps %.6f)\n", \
                __FILE__, __LINE__, #actual, _a, _e, _eps); \
        return 1; \
    } \
} while (0)

/* Helper: append an axis-aligned box (8 verts + 6 quad faces with outward normals) */
typedef struct BoxBuilder {
    jkRpVec3 verts[256];
    int numVerts;
    int indices[256 * 4];
    int numIdx;
    jkRpFaceDesc faces[256];
    int numFaces;
} BoxBuilder;

static void bb_init(BoxBuilder* b)
{
    memset(b, 0, sizeof(*b));
}

static void bb_add_face(BoxBuilder* b, int a, int c, int d, int e, float nx, float ny, float nz)
{
    int base = b->numIdx;
    b->indices[base + 0] = a;
    b->indices[base + 1] = c;
    b->indices[base + 2] = d;
    b->indices[base + 3] = e;
    b->numIdx += 4;

    jkRpFaceDesc* f = &b->faces[b->numFaces++];
    f->numVertices = 4;
    f->vertexIndices = &b->indices[base];
    f->hasNormal = 1;
    f->normal = (jkRpVec3){ nx, ny, nz };
}

static void bb_add_box(BoxBuilder* b, float x0, float x1, float y0, float y1, float z0, float z1)
{
    int v = b->numVerts;
    b->verts[v + 0] = (jkRpVec3){ x0, y0, z0 };
    b->verts[v + 1] = (jkRpVec3){ x1, y0, z0 };
    b->verts[v + 2] = (jkRpVec3){ x1, y1, z0 };
    b->verts[v + 3] = (jkRpVec3){ x0, y1, z0 };
    b->verts[v + 4] = (jkRpVec3){ x0, y0, z1 };
    b->verts[v + 5] = (jkRpVec3){ x1, y0, z1 };
    b->verts[v + 6] = (jkRpVec3){ x1, y1, z1 };
    b->verts[v + 7] = (jkRpVec3){ x0, y1, z1 };
    b->numVerts += 8;

    /* Top (+Z), Bottom (-Z), Front (-Y), Back (+Y), Left (-X), Right (+X) */
    bb_add_face(b, v + 4, v + 5, v + 6, v + 7,  0.0f,  0.0f,  1.0f);
    bb_add_face(b, v + 0, v + 3, v + 2, v + 1,  0.0f,  0.0f, -1.0f);
    bb_add_face(b, v + 0, v + 1, v + 5, v + 4,  0.0f, -1.0f,  0.0f);
    bb_add_face(b, v + 2, v + 3, v + 7, v + 6,  0.0f,  1.0f,  0.0f);
    bb_add_face(b, v + 0, v + 4, v + 7, v + 3, -1.0f,  0.0f,  0.0f);
    bb_add_face(b, v + 1, v + 2, v + 6, v + 5,  1.0f,  0.0f,  0.0f);
}

static jkRpModelDesc bb_model(const BoxBuilder* b, jkRpMeshDesc* outMesh, jkRpNodeDesc* outNode)
{
    outMesh->numVertices = b->numVerts;
    outMesh->vertices = b->verts;
    outMesh->numFaces = b->numFaces;
    outMesh->faces = b->faces;

    outNode->meshIdx = 0;
    outNode->parentIdx = -1;
    outNode->pos = (jkRpVec3){ 0.0f, 0.0f, 0.0f };
    outNode->rot = (jkRpVec3){ 0.0f, 0.0f, 0.0f };
    outNode->pivot = (jkRpVec3){ 0.0f, 0.0f, 0.0f };

    jkRpModelDesc m;
    m.numMeshes = 1;
    m.meshes = outMesh;
    m.numNodes = 1;
    m.nodes = outNode;
    return m;
}

static int test_furniture_classification(void)
{
    /* Standard uncaptured seats & beds (NOTE: JKDF2 _decor templates inherit move=path with 0 frames!) */
    CHECK(jkRoleplay_ClassifyFurnitureName("chair3.3do", "chair3", 1, 0, 0) == JKRP_FURN_SEAT);
    CHECK(jkRoleplay_ClassifyFurnitureName("chair3m.3do", "minichair3", 1, 0, 0) == JKRP_FURN_SEAT);
    CHECK(jkRoleplay_ClassifyFurnitureName("sofa.3do", "sofa", 1, 0, 0) == JKRP_FURN_SEAT);
    CHECK(jkRoleplay_ClassifyFurnitureName("couch.3do", "couch", 1, 0, 0) == JKRP_FURN_SEAT);
    CHECK(jkRoleplay_ClassifyFurnitureName("bench.3do", "bench", 1, 0, 0) == JKRP_FURN_SEAT);
    CHECK(jkRoleplay_ClassifyFurnitureName("barstool.3do", "barstool", 1, 0, 0) == JKRP_FURN_SEAT);
    CHECK(jkRoleplay_ClassifyFurnitureName("chr4.3do", "chair04", 1, 0, 0) == JKRP_FURN_SEAT);
    CHECK(jkRoleplay_ClassifyFurnitureName("comchair1.3do", "boatchair", 1, 0, 0) == JKRP_FURN_SEAT);
    CHECK(jkRoleplay_ClassifyFurnitureName("captchair.3do", "captchair", 1, 0, 0) == JKRP_FURN_SEAT);
    CHECK(jkRoleplay_ClassifyFurnitureName("bed.3do", "bed", 1, 0, 0) == JKRP_FURN_BED);
    CHECK(jkRoleplay_ClassifyFurnitureName("bed.3do", "bed", 0, 0, 0) == JKRP_FURN_BED);

    /* Explicit exclusions (sunbathr NPC prop, tables, desks, doors, switches, crates) */
    CHECK(jkRoleplay_ClassifyFurnitureName("sunbathr.3do", "sunbather", 0, 0, 0) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("table2.3do", "table", 0, 0, 0) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("bartable.3do", "bartable", 0, 0, 0) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("desk.3do", "tdesk", 0, 0, 0) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("crate01.3do", "crate", 0, 0, 0) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("door01.3do", "door", 0, 0, 0) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("elev.3do", "resortelev", 0, 0, 0) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("switch.3do", "panel", 0, 0, 0) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("benchweight.3do", "benchweight", 0, 0, 0) == JKRP_FURN_NONE);

    /* Drazen Isle secret sliding bed #79 (captured + path mover + frames) MUST NOT be hijacked */
    CHECK(jkRoleplay_ClassifyFurnitureName("bed.3do", "bed", 1, 2, 1) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("bed.3do", "bed", 0, 2, 0) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("bed.3do", "bed", 0, 0, 1) == JKRP_FURN_NONE);
    CHECK(jkRoleplay_ClassifyFurnitureName("chair.3do", "chair", 0, 0, 1) == JKRP_FURN_NONE);

    /* Dralloc / Caesars / Mall toilets: allowed even when captured by wavcons.cog + _decor move=path (0 frames)! */
    CHECK(jkRoleplay_ClassifyFurnitureName("toilet2.3do", "soundpot", 1, 0, 1) == JKRP_FURN_TOILET);
    CHECK(jkRoleplay_ClassifyFurnitureName("toilet2.3do", "toilet", 1, 0, 1) == JKRP_FURN_TOILET);
    CHECK(jkRoleplay_ClassifyFurnitureName("toilet2.3do", "shitter", 1, 0, 1) == JKRP_FURN_TOILET);
    /* But never if it's an animated path-moving secret toilet door (numFrames > 0)! */
    CHECK(jkRoleplay_ClassifyFurnitureName("toilet2.3do", "toilet", 1, 2, 1) == JKRP_FURN_NONE);

    return 0;
}

static int test_geometry_solver_iconic_models(void)
{
    BoxBuilder b;
    jkRpMeshDesc mesh;
    jkRpNodeDesc node;
    jkRpFurnitureGeom geom;

    /* 1. Stock bed.3do: [-0.125,0.125] x [-0.200,0.200] x [-0.050,0.072], mattress +0.050, pillow at +Y */
    bb_init(&b);
    bb_add_box(&b, -0.125f, 0.125f, -0.200f, 0.200f, -0.050f, 0.050f); /* mattress */
    bb_add_box(&b, -0.100f, 0.100f,  0.110f, 0.195f,  0.050f, 0.072f); /* pillow at +Y */
    jkRpModelDesc mBed = bb_model(&b, &mesh, &node);
    CHECK(jkRoleplay_AnalyzeFurnitureModel(&mBed, JKRP_FURN_BED, 0, 0.0f, 0.0f, &geom));
    CHECK(geom.valid);
    CHECK(geom.hasBackrest == 1);
    CHECK_NEAR(geom.seatZ, 0.050f, 0.002f);
    CHECK_NEAR(geom.centerX, 0.0f, 0.002f);
    CHECK_NEAR(geom.centerY, 0.0f, 0.002f);
    CHECK(geom.localFaceY > 0.95f); /* Head aligns toward +Y pillow! */
    CHECK_NEAR(geom.localSeatX, geom.centerX, 0.002f); /* Beds never shift forward for knee clearance */
    CHECK_NEAR(geom.localSeatY, geom.centerY, 0.002f);
    CHECK_NEAR(geom.seatZ - JKRP_SLEEP_BACK_Z, 0.170f, 0.002f);

    /* 2. Stock sofa.3do: [-0.133,0.133] x [-0.068,0.068] x [-0.073,0.073], seat -0.025, backrest +Y */
    bb_init(&b);
    bb_add_box(&b, -0.133f, 0.133f, -0.068f, 0.068f, -0.073f, -0.025f); /* seat base */
    bb_add_box(&b, -0.133f, 0.133f,  0.032f, 0.068f, -0.025f,  0.073f); /* backrest at +Y */
    jkRpModelDesc mSofa = bb_model(&b, &mesh, &node);
    CHECK(jkRoleplay_AnalyzeFurnitureModel(&mSofa, JKRP_FURN_SEAT, 1, 0.06f, -0.02f, &geom));
    CHECK(geom.hasBackrest == 1);
    CHECK(geom.isMultiSeat == 1);
    CHECK_NEAR(geom.seatZ, -0.025f, 0.002f);
    CHECK(geom.localFaceY < -0.95f); /* Backrest +Y -> sitter faces -Y! */
    CHECK_NEAR(geom.localSeatX, 0.06f, 0.002f); /* Multi-seat preserves aimed X! */
    CHECK_NEAR(geom.localSeatY, -0.030f, 0.002f); /* Deep sofa (0.136) shifts hips forward toward -Y lip */
    CHECK_NEAR(geom.seatZ - JKRP_SIT_HIP_BOTTOM_Z, 0.015f, 0.002f);

    /* 3. Caesar's Palace couch.3do: OFF-CENTER x in [-0.011, 0.489], y in [-0.010, 0.141], INVERTED -Y backrest! */
    bb_init(&b);
    bb_add_box(&b, -0.011f, 0.489f, -0.010f, 0.141f, -0.110f, -0.025f); /* seat cushion */
    bb_add_box(&b, -0.011f, 0.489f, -0.010f, 0.030f, -0.025f,  0.090f); /* backrest at -Y */
    jkRpModelDesc mCouch = bb_model(&b, &mesh, &node);
    CHECK(jkRoleplay_AnalyzeFurnitureModel(&mCouch, JKRP_FURN_SEAT, 1, 0.48f, 0.08f, &geom));
    CHECK(geom.hasBackrest == 1);
    CHECK(geom.isMultiSeat == 1);
    CHECK_NEAR(geom.centerX, 0.239f, 0.002f);
    CHECK_NEAR(geom.centerY, 0.0655f, 0.002f);
    CHECK_NEAR(geom.seatZ, -0.025f, 0.002f);
    CHECK(geom.localFaceY > 0.95f); /* Backrest -Y -> sitter faces +Y! */
    CHECK_NEAR(geom.localSeatX, 0.439f, 0.002f); /* Clamped 0.05 JKU inside maxX=0.489! */
    CHECK_NEAR(geom.localSeatY, 0.1030f, 0.002f); /* Deep couch (0.151) shifts hips forward toward +Y lip */

    /* 4. Drazen Isle bench.3do: [-0.200,0.200] x [-0.038,0.038] x [-0.050,0.050], backless */
    bb_init(&b);
    bb_add_box(&b, -0.200f, 0.200f, -0.038f, 0.038f, -0.050f, 0.050f);
    jkRpModelDesc mBench = bb_model(&b, &mesh, &node);
    CHECK(jkRoleplay_AnalyzeFurnitureModel(&mBench, JKRP_FURN_SEAT, 1, -0.10f, 0.10f, &geom));
    CHECK(geom.hasBackrest == 0);
    CHECK(geom.isMultiSeat == 1);
    CHECK(geom.preservePlayerFacing == 0);
    CHECK_NEAR(geom.seatZ, 0.050f, 0.002f);
    CHECK_NEAR(geom.localSeatX, -0.10f, 0.002f);
    CHECK(geom.localFaceY > 0.95f); /* Approached from +Y -> faces +Y */

    /* Approach same bench from -Y side -> flips to face -Y! */
    CHECK(jkRoleplay_AnalyzeFurnitureModel(&mBench, JKRP_FURN_SEAT, 1, 0.08f, -0.10f, &geom));
    CHECK(geom.localFaceY < -0.95f);
    CHECK_NEAR(geom.localSeatX, 0.08f, 0.002f);

    /* 5. Dralloc barstool.3do: [-0.033,0.033] x [-0.020,0.020] x [-0.060,0.020], backless round/compact */
    bb_init(&b);
    bb_add_box(&b, -0.033f, 0.033f, -0.020f, 0.020f, -0.060f, 0.020f);
    jkRpModelDesc mStool = bb_model(&b, &mesh, &node);
    CHECK(jkRoleplay_AnalyzeFurnitureModel(&mStool, JKRP_FURN_SEAT, 1, 0.0f, -0.10f, &geom));
    CHECK(geom.hasBackrest == 0);
    CHECK(geom.isMultiSeat == 0);
    CHECK(geom.preservePlayerFacing == 1);
    CHECK_NEAR(geom.seatZ, 0.020f, 0.002f);

    /* 6. Hierarchy node transform + pivot verification (child node shifted +0.05 in Z and rotated 90 deg yaw) */
    BoxBuilder bSeat, bBack;
    bb_init(&bSeat);
    bb_add_box(&bSeat, -0.04f, 0.04f, -0.04f, 0.04f, 0.00f, 0.05f);
    bb_init(&bBack);
    bb_add_box(&bBack, -0.04f, 0.04f,  0.02f, 0.04f, 0.05f, 0.14f);

    jkRpMeshDesc hMeshes[2] = {
        { bSeat.numVerts, bSeat.verts, bSeat.numFaces, bSeat.faces },
        { bBack.numVerts, bBack.verts, bBack.numFaces, bBack.faces }
    };
    jkRpNodeDesc hNodes[2] = {
        { 0, -1, { 0.0f, 0.0f, 0.02f }, { 0.0f, 90.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } },
        { 1,  0, { 0.0f, 0.0f, 0.00f }, { 0.0f,  0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } }
    };
    jkRpModelDesc mHier = { 2, hMeshes, 2, hNodes };
    CHECK(jkRoleplay_AnalyzeFurnitureModel(&mHier, JKRP_FURN_SEAT, 0, 0.0f, 0.0f, &geom));
    CHECK(geom.hasBackrest == 1);
    CHECK_NEAR(geom.seatZ, 0.07f, 0.002f); /* 0.05 + root z offset 0.02 */
    /* Yaw +90 rotates local +Y to -X, so backrest is at -X -> sitter faces +X! */
    CHECK(geom.localFaceX > 0.95f);
    /* Narrow chair (depth 0.08 <= 0.11) stays centered without deep-couch forward shift */
    CHECK_NEAR(geom.localSeatX, geom.centerX, 0.002f);
    CHECK_NEAR(geom.localSeatY, geom.centerY, 0.002f);

    return 0;
}

typedef struct FakeRng {
    uint32_t seq[8];
    int pos;
} FakeRng;

static uint32_t fake_rng_next(void* ctx)
{
    FakeRng* r = (FakeRng*)ctx;
    uint32_t v = r->seq[r->pos % 8];
    r->pos++;
    return v;
}

static int test_dice_roller(void)
{
    FakeRng rng = { { 19, 0, 5, 3, 2, 1, 0, 4 }, 0 };
    jkRpDiceResult res;
    char buf[160];

    /* Default -> 1d20 */
    CHECK(jkRoleplay_RollDice("", fake_rng_next, &rng, &res));
    CHECK(res.valid && res.numDice == 1 && res.numSides == 20 && res.total == 20);
    jkRoleplay_FormatDiceResult("Kyle", &res, buf, sizeof(buf));
    CHECK(strcmp(buf, "* Kyle rolls 1d20: 20 *") == 0);

    /* Plain N -> 1d100 */
    rng.pos = 0;
    CHECK(jkRoleplay_RollDice("100", fake_rng_next, &rng, &res));
    CHECK(res.numDice == 1 && res.numSides == 100 && res.total == 20);

    /* 2d6 -> rolls [1, 6] => sum 7 (since seq[1]=0 -> +1=1, seq[2]=5 -> +1=6) */
    rng.pos = 1;
    CHECK(jkRoleplay_RollDice("2d6", fake_rng_next, &rng, &res));
    CHECK(res.numDice == 2 && res.numSides == 6);
    CHECK(res.rolls[0] == 1 && res.rolls[1] == 6 && res.total == 7);
    jkRoleplay_FormatDiceResult("Jan", &res, buf, sizeof(buf));
    CHECK(strcmp(buf, "* Jan rolls 2d6: [1+6] = 7 *") == 0);

    /* Modifier 3d8+4 */
    rng.pos = 1;
    CHECK(jkRoleplay_RollDice("3D8+4", fake_rng_next, &rng, &res));
    CHECK(res.numDice == 3 && res.numSides == 8 && res.modifier == 4);
    CHECK(res.total == (1 + 6 + 4) + 4);

    /* Invalid expressions rejected cleanly */
    CHECK(!jkRoleplay_RollDice("0d6", fake_rng_next, &rng, &res));
    CHECK(!jkRoleplay_RollDice("25d6", fake_rng_next, &rng, &res));
    CHECK(!jkRoleplay_RollDice("1d1", fake_rng_next, &rng, &res));
    CHECK(!jkRoleplay_RollDice("1d1001", fake_rng_next, &rng, &res));
    CHECK(!jkRoleplay_RollDice("notdice", fake_rng_next, &rng, &res));
    CHECK(!jkRoleplay_RollDice("2d6xyz", fake_rng_next, &rng, &res));

    return 0;
}

static int test_slash_parser_and_contracts(void)
{
    /* Verify exact Pose ID contract 0..9 */
    CHECK(strcmp(jkRoleplay_GetPoseName(0), "none") == 0);
    CHECK(strcmp(jkRoleplay_GetPoseName(1), "sit") == 0);
    CHECK(strcmp(jkRoleplay_GetPoseName(2), "sitground") == 0);
    CHECK(strcmp(jkRoleplay_GetPoseName(3), "sleep") == 0);
    CHECK(strcmp(jkRoleplay_GetPoseName(4), "meditate") == 0);
    CHECK(strcmp(jkRoleplay_GetPoseName(5), "kneel") == 0);
    CHECK(strcmp(jkRoleplay_GetPoseName(6), "lean") == 0);
    CHECK(strcmp(jkRoleplay_GetPoseName(7), "dance") == 0);
    CHECK(strcmp(jkRoleplay_GetPoseName(8), "surrender") == 0);
    CHECK(strcmp(jkRoleplay_GetPoseName(9), "emote") == 0);

    /* Verify exact Emote ID contract 1..15 + priorities + flags + filenames */
    const jkRpEmoteSpec* bow = jkRoleplay_GetEmoteSpec(1);
    CHECK(bow && strcmp(bow->keyFilename, "rp_bow.key") == 0 && bow->lowPri == 4 && bow->highPri == 6 && bow->playFlags == 0x28 && !bow->isUpperBody);

    const jkRpEmoteSpec* wave = jkRoleplay_GetEmoteSpec(2);
    CHECK(wave && strcmp(wave->keyFilename, "rp_wave.key") == 0 && wave->lowPri == 5 && wave->highPri == 7 && wave->playFlags == 0x28 && wave->isUpperBody);

    const jkRpEmoteSpec* drink = jkRoleplay_GetEmoteSpec(4);
    CHECK(drink && strcmp(drink->keyFilename, "rp_drink.key") == 0 && drink->isUpperBody && drink->playFlags == 0x28);

    const jkRpEmoteSpec* dance = jkRoleplay_GetEmoteSpec(8);
    CHECK(dance && strcmp(dance->keyFilename, "rp_dance.key") == 0 && dance->playFlags == 0x00 && dance->isLockedPose);

    const jkRpEmoteSpec* meditate = jkRoleplay_GetEmoteSpec(9);
    CHECK(meditate && strcmp(meditate->keyFilename, "rp_meditate.key") == 0 && meditate->playFlags == 0x00 && meditate->isLockedPose);

    const jkRpEmoteSpec* sit = jkRoleplay_GetEmoteSpec(14);
    CHECK(sit && strcmp(sit->keyFilename, "rp_sit.key") == 0 && sit->playFlags == 0x04 && sit->isLockedPose);

    const jkRpEmoteSpec* sleep = jkRoleplay_GetEmoteSpec(15);
    CHECK(sleep && strcmp(sleep->keyFilename, "rp_sleep.key") == 0 && sleep->playFlags == 0x04 && sleep->isLockedPose);

    /* Verify slash parser */
    jkRpSlashParsed p;
    CHECK(!jkRoleplay_ParseSlashCommand("hello world", &p));
    CHECK(jkRoleplay_ParseSlashCommand("  /ME   takes a seat at the bar   ", &p));
    CHECK(p.cmdId == JKRP_CMD_ME && strcmp(p.args, "takes a seat at the bar") == 0);

    CHECK(jkRoleplay_ParseSlashCommand("/drink", &p));
    CHECK(p.cmdId == JKRP_CMD_EMOTE && p.shortcutEmote == JKRP_EMOTE_DRINK);

    CHECK(jkRoleplay_ParseSlashCommand("/w psst meet at Drazen Cafe", &p));
    CHECK(p.cmdId == JKRP_CMD_WHISPER && strcmp(p.args, "psst meet at Drazen Cafe") == 0);

    CHECK(jkRoleplay_ParseSlashCommand("/orbit", &p));
    CHECK(p.cmdId == JKRP_CMD_CAM);

    CHECK(jkRoleplay_ParseSlashCommand("/unknowncmd foo", &p));
    CHECK(p.cmdId == JKRP_CMD_UNKNOWN && strcmp(p.verb, "unknowncmd") == 0);

    return 0;
}

static int test_time_locks_credits_state_machines(void)
{
    /* Time of day */
    jkRpTimePreset tp;
    CHECK(jkRoleplay_ParseTimeOfDay("night", &tp));
    CHECK(tp.valid && !tp.isReset && tp.ambientScale < 0.35f && tp.tintB > 0.10f && tp.surfaceExtraDelta < -0.3f);

    CHECK(jkRoleplay_ParseTimeOfDay("day", &tp));
    CHECK(tp.valid && !tp.isReset && fabsf(tp.ambientScale - 1.0f) < 0.01f && fabsf(tp.tintB) < 0.01f);

    CHECK(jkRoleplay_ParseTimeOfDay("dawn", &tp));
    CHECK(tp.valid && tp.tintR > 0.04f);

    CHECK(jkRoleplay_ParseTimeOfDay("dusk", &tp));
    CHECK(tp.valid && tp.tintR > 0.08f);

    CHECK(jkRoleplay_ParseTimeOfDay("reset", &tp));
    CHECK(tp.valid && tp.isReset);

    CHECK(jkRoleplay_ParseTimeOfDay("-1", &tp));
    CHECK(tp.valid && tp.isReset);

    CHECK(!jkRoleplay_ParseTimeOfDay("25", &tp));
    CHECK(!jkRoleplay_ParseTimeOfDay("blarg", &tp));

    /* Door lock table */
    jkRpDoorLockTable locks;
    jkRoleplay_LockTableClear(&locks);
    CHECK(!jkRoleplay_LockTableIsLocked(&locks, 42, 1001));
    CHECK(jkRoleplay_LockTableSetLocked(&locks, 42, 1001, 1, "Kyle"));
    CHECK(jkRoleplay_LockTableIsLocked(&locks, 42, 1001));
    CHECK(!jkRoleplay_LockTableIsLocked(&locks, 42, 1002)); /* signature guard! */
    CHECK(jkRoleplay_LockTableSetLocked(&locks, 42, 1001, 0, NULL));
    CHECK(!jkRoleplay_LockTableIsLocked(&locks, 42, 1001));

    /* Credits state machine */
    jkRpCreditAccount acct;
    jkRoleplay_CreditsInit(&acct, 100);
    CHECK(acct.balance == 100);
    CHECK(jkRoleplay_CreditsTrySpend(&acct, 40) == 1 && acct.balance == 60);
    CHECK(jkRoleplay_CreditsTrySpend(&acct, 75) == 0 && acct.balance == 60);
    CHECK(jkRoleplay_CreditsAdd(&acct, -200) == 0 && acct.balance == 0);
    CHECK(jkRoleplay_CreditsAdd(&acct, 500) == 500 && acct.balance == 500);

    return 0;
}

static int test_seated_gunplay_and_swivel(void)
{
    /* Verify 16th keyframe contract constants */
    CHECK(strcmp(JKRP_KEY_SIT_ARMED, "rp_sit_armed.key") == 0);
    CHECK(JKRP_SIT_ARMED_LOW_PRI == 2);
    CHECK(JKRP_SIT_ARMED_HIGH_PRI == 6);
    CHECK(JKRP_SIT_ARMED_FLAGS == 0x04);

    /* JK1 weapon classification: guns (2..9) -> armed sit; fists (1), saber (10), none (0) -> relaxed sit */
    CHECK(!jkRoleplay_IsSeatedGunWeapon(0, 0, 0));
    CHECK(!jkRoleplay_IsSeatedGunWeapon(1, 0, 0));  /* Fists */
    for (int bin = 2; bin <= 9; ++bin) {
        CHECK(jkRoleplay_IsSeatedGunWeapon(bin, 0, 0));
        CHECK(!jkRoleplay_IsSeatedGunWeapon(bin, 1, 0)); /* Holstered always relaxes to rp_sit.key */
    }
    CHECK(!jkRoleplay_IsSeatedGunWeapon(10, 0, 0)); /* Lightsaber */

    /* MotS weapon classification: 121=Fists, 131=Lightsaber, 122..140 (excl. 131)=guns */
    CHECK(!jkRoleplay_IsSeatedGunWeapon(120, 0, 1));
    CHECK(!jkRoleplay_IsSeatedGunWeapon(121, 0, 1)); /* MotS Fists */
    CHECK(jkRoleplay_IsSeatedGunWeapon(122, 0, 1));  /* MotS Bryar */
    CHECK(jkRoleplay_IsSeatedGunWeapon(123, 0, 1));  /* MotS Stormtrooper Rifle */
    CHECK(!jkRoleplay_IsSeatedGunWeapon(131, 0, 1)); /* MotS Lightsaber */
    CHECK(jkRoleplay_IsSeatedGunWeapon(132, 0, 1));  /* MotS Blastech */
    CHECK(!jkRoleplay_IsSeatedGunWeapon(135, 0, 1)); /* MotS Tusken Prod (melee) */
    CHECK(!jkRoleplay_IsSeatedGunWeapon(122, 1, 1)); /* Holstered */

    /* Smooth ±90 deg seated torso swivel clamp */
    CHECK_NEAR(jkRoleplay_ClampSeatedHeadYaw(0.0f), 0.0f, 1e-5f);
    CHECK_NEAR(jkRoleplay_ClampSeatedHeadYaw(45.5f), 45.5f, 1e-5f);
    CHECK_NEAR(jkRoleplay_ClampSeatedHeadYaw(-62.25f), -62.25f, 1e-5f);
    CHECK_NEAR(jkRoleplay_ClampSeatedHeadYaw(135.0f), 90.0f, 1e-5f);
    CHECK_NEAR(jkRoleplay_ClampSeatedHeadYaw(-140.0f), -90.0f, 1e-5f);

    return 0;
}

int main(void)
{
    if (test_furniture_classification()) return 1;
    if (test_geometry_solver_iconic_models()) return 1;
    if (test_dice_roller()) return 1;
    if (test_slash_parser_and_contracts()) return 1;
    if (test_time_locks_credits_state_machines()) return 1;
    if (test_seated_gunplay_and_swivel()) return 1;

    puts("ALL ROLEPLAY HOST UNIT TESTS PASSED!");
    return 0;
}
