// Tests a spinning pickup's orient and the angles a message sends for it,
// with the engine's own matrix code, the frame loop of sithUpdate
// (src/Main/sithMain.c) rebuilt around the physics step that turns it
// (sithPhysics_UpdateThingPhysics) and made-up frames. Built and run by
// spin-test.sh, which cuts the functions out of the sources.
//
// Each step turns a pickup by a small rotation (90 degrees a second), which
// leaves its orient a little smaller; the physics puts it right every 8th
// time (rdMatrix_Normalize34). That went by frames, and with fixed physics
// steps a frame can run none: at 240 or 300 frames a second (150 steps) or
// 100 (50 steps) the frames that were a pickup's turn could be those that ran
// none, for a minute or more, and rdMatrix_ExtractAngles34 reads a shrunk
// orient as pitch and roll. The host sent those in the keyframe a game
// watching the room starts from, which drew the pickup tipped over (Antonio,
// 2026-11-29). Checked here:
// - counted by steps (SITHPHYSICS_NORMALIZE_DUE), at refresh rates from 30 to
//   1000 Hz, steady and uneven, with 150 and 50 steps a second, a pickup's
//   orient stays its size and the angles sent for it stay upright;
// - the angles sent (sithDSSThing_ExtractSentAngles) for an orient that went
//   ten minutes with no fix-up at all are upright;
// - any turn (bolts, debris, a dead player) comes back from the angles sent
//   for it, shrunk a little or not;
// - counted by frames, as before, at 240 Hz, and read as before, the angles
//   tip over, which shows the test sees the fault.

#define _USE_MATH_DEFINES
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef float flex_t;
typedef double flex_d_t;
typedef float flex32_t;
typedef struct { flex_t x, y, z; } rdVector3;
typedef struct { rdVector3 rvec, lvec, uvec, scale; } rdMatrix34;
typedef struct { uint32_t idx; rdMatrix34 orient; } SithThing;

#define QOL_IMPROVEMENTS
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define NO_ALIAS
#define MATH_FUNC
#define stdPlatform_Memcpy32 memcpy

static uint32_t sithPhysics_stepIdx = 0;

flex_t stdMath_FlexPower(flex_t base, int32_t exponent);
flex_t stdMath_Floor(flex_t a);
flex_t stdMath_NormalizeAngle(flex_t angle);
flex_t stdMath_Sqrt(flex_t a);
void stdMath_SinCos(flex_t angle, flex_t *pSinOut, flex_t *pCosOut);
flex_t stdMath_ArcSin3(flex_t num);
flex_t rdVector_Dot3(const rdVector3* a, const rdVector3* b);
flex_t rdVector_Len3(const rdVector3* vec);
flex_t rdVector_Normalize3Acc(rdVector3 *vec);
void rdMatrix_Build34(rdMatrix34* res, const rdVector3* pyr, const rdVector3* pos);
void rdMatrix_BuildRotate34(rdMatrix34 *mat, const rdVector3 *pyr);
void rdMatrix_Copy34(rdMatrix34 *dst, const rdMatrix34 *src);
void rdMatrix_Multiply34(rdMatrix34* dest, const rdMatrix34* a, const rdMatrix34* b);
void rdMatrix_PreMultiply34(rdMatrix34 *a, const rdMatrix34 *b);
void rdMatrix_Normalize34(rdMatrix34 *mat);
void rdMatrix_ExtractAngles34(const rdMatrix34* mat, rdVector3 *pyr);

#include "stdMathTables.h"
#include "spin-code.inc"

static int failures = 0;
static int checks = 0;

#define CHECK(cond, ...) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        printf("FAIL %s:%d: ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); \
        printf("\n"); \
    } \
} while (0)

static uint32_t rng = 12345;
static double frand(void)
{
    rng = rng * 1103515245u + 12345u;
    return (double)((rng >> 8) & 0xFFFFFF) / (double)0x1000000;
}

// How far from upright angles say a thing is: the larger of pitch and roll.
static double Tilt(const rdVector3* pPyr)
{
    return fabs(pPyr->x) > fabs(pPyr->z) ? fabs(pPyr->x) : fabs(pPyr->z);
}

static double LvecLen(const rdMatrix34* m)
{
    return sqrt((double)m->lvec.x * m->lvec.x + (double)m->lvec.y * m->lvec.y + (double)m->lvec.z * m->lvec.z);
}

static float MaxDiff(const rdMatrix34* a, const rdMatrix34* b)
{
    const float* pa = (const float*)a;
    const float* pb = (const float*)b;
    float d = 0;
    for (int i = 0; i < 9; i++)
    {
        float e = fabsf(pa[i] - pb[i]);
        if (e > d)
            d = e;
    }
    return d;
}

typedef struct
{
    double sizeOff;  // furthest the orient's size got from 1
    double sentTilt; // most pitch or roll sent for it (sithDSSThing_ExtractSentAngles)
    double oldTilt;  // most read straight off it (rdMatrix_ExtractAngles34), as before
} SpinResult;

// A pickup at idx spinning for secs of frames hz a second, each up to jitter
// (a share) longer or shorter, physics at stepsPerSec; the fix-up every 8th
// step (bySteps) or every 8th frame (as before). The angles are taken after
// every frame, as a keyframe could be.
static SpinResult Spin(uint32_t idx, double hz, double jitter, double stepsPerSec, int bySteps, double secs)
{
    SpinResult r = {0, 0, 0};
    SithThing thing;
    memset(&thing, 0, sizeof(thing));
    thing.idx = idx;
    rdVector3 zero = {0, 0, 0};
    rdMatrix_Build34(&thing.orient, &zero, &zero);
    const flex_t step = (flex_t)(1.0 / stepsPerSec);
    rdVector3 angVel = {0, 90, 0};
    uint32_t tick = 0;
    double rollover = 0, t = 0;
    sithPhysics_stepIdx = (uint32_t)(frand() * 1000);
    while (t < secs)
    {
        double frame = (1.0 + (frand() * 2 - 1) * jitter) / hz;
        t += frame;
        tick++; // jkPlayer_currentTickIdx
        // As sithUpdate's fixed steps
        double combined = frame + rollover;
        uint32_t whole = (uint32_t)(float)round((float)(combined * stepsPerSec));
        rollover = combined - (double)whole * (double)step;
        for (uint32_t i = 0; i < whole; i++)
        {
            sithPhysics_stepIdx++; // sithThing_Update
            rdVector3 a3 = {angVel.x * step, angVel.y * step, angVel.z * step};
            rdMatrix34 a;
            rdMatrix_BuildRotate34(&a, &a3);
            rdMatrix_PreMultiply34(&thing.orient, &a); // sithCollision_RotateThing
            if (bySteps ? SITHPHYSICS_NORMALIZE_DUE(&thing) : (((tick + (idx & 0xFF)) & 7) == 0))
                rdMatrix_Normalize34(&thing.orient);
        }
        rdVector3 pyr;
        sithDSSThing_ExtractSentAngles(&thing, &pyr);
        if (Tilt(&pyr) > r.sentTilt)
            r.sentTilt = Tilt(&pyr);
        rdMatrix_ExtractAngles34(&thing.orient, &pyr);
        if (Tilt(&pyr) > r.oldTilt)
            r.oldTilt = Tilt(&pyr);
        double off = fabs(LvecLen(&thing.orient) - 1.0);
        if (off > r.sizeOff)
            r.sizeOff = off;
    }
    return r;
}

int main(void)
{
    // By steps, at every refresh rate: the size stays, nothing tips.
    const double aHz[] = {30, 60, 75, 100, 120, 144, 165, 240, 300, 360, 1000};
    const double aSteps[] = {150, 50};
    const double aJitter[] = {0, 0.02};
    double worstSize = 0, worstSent = 0;
    for (size_t h = 0; h < sizeof(aHz) / sizeof(aHz[0]); h++)
        for (size_t s = 0; s < sizeof(aSteps) / sizeof(aSteps[0]); s++)
            for (size_t j = 0; j < sizeof(aJitter) / sizeof(aJitter[0]); j++)
                for (uint32_t idx = 40; idx < 48; idx++)
                {
                    SpinResult r = Spin(idx, aHz[h], aJitter[j], aSteps[s], 1, 120);
                    CHECK(r.sizeOff < 2e-4, "%g Hz, %g steps, jitter %g, idx %u: orient size off by %g",
                          aHz[h], aSteps[s], aJitter[j], idx, r.sizeOff);
                    CHECK(r.sentTilt < 0.1, "%g Hz, %g steps, jitter %g, idx %u: sent %g degrees of tilt",
                          aHz[h], aSteps[s], aJitter[j], idx, r.sentTilt);
                    if (r.sizeOff > worstSize)
                        worstSize = r.sizeOff;
                    if (r.sentTilt > worstSent)
                        worstSent = r.sentTilt;
                }
    printf("by steps, 30-1000 Hz: orient size within %.2g of 1, sent tilt at most %.3f degrees\n", worstSize, worstSent);

    // As before, by frames at 240 Hz and read straight off the orient: the
    // pickups whose turn falls on the frames that run no step tip over. The
    // angles sent from the same orient don't.
    double oldWorst = 0, oldSent = 0;
    for (uint32_t idx = 40; idx < 48; idx++)
    {
        SpinResult r = Spin(idx, 240, 0, 150, 0, 120);
        if (r.oldTilt > oldWorst)
            oldWorst = r.oldTilt;
        if (r.sentTilt > oldSent)
            oldSent = r.sentTilt;
    }
    CHECK(oldWorst > 5, "by frames at 240 Hz the old angles tipped only %g degrees: the test doesn't see the fault", oldWorst);
    CHECK(oldSent < 0.1, "by frames at 240 Hz the angles sent tipped %g degrees", oldSent);
    printf("by frames at 240 Hz, as before: read as before %.1f degrees of tilt, as sent now %.3f\n", oldWorst, oldSent);

    // Ten minutes with no fix-up at all.
    {
        SithThing thing;
        memset(&thing, 0, sizeof(thing));
        thing.idx = 42;
        rdVector3 zero = {0, 0, 0}, a3 = {0, (flex_t)(90.0 / 150.0), 0}, pyr, pyrOld;
        rdMatrix34 a;
        rdMatrix_Build34(&thing.orient, &zero, &zero);
        rdMatrix_BuildRotate34(&a, &a3);
        for (int i = 0; i < 150 * 600; i++)
            rdMatrix_PreMultiply34(&thing.orient, &a);
        sithDSSThing_ExtractSentAngles(&thing, &pyr);
        rdMatrix_ExtractAngles34(&thing.orient, &pyrOld);
        CHECK(Tilt(&pyr) < 0.1, "after ten minutes unfixed the angles sent tip %g degrees", Tilt(&pyr));
        CHECK(Tilt(&pyrOld) > 30, "after ten minutes unfixed the old angles tip only %g degrees", Tilt(&pyrOld));
        printf("ten minutes unfixed (size %.3f): old angles %.1f/%.1f/%.1f, sent %.3f/%.1f/%.3f\n",
               LvecLen(&thing.orient), pyrOld.x, pyrOld.y, pyrOld.z, pyr.x, pyr.y, pyr.z);
    }

    // Any turn comes back from the angles sent for it.
    {
        float worst = 0;
        for (int i = 0; i < 100000; i++)
        {
            rdVector3 p = {(flex_t)(frand() * 170 - 85), (flex_t)(frand() * 360 - 180), (flex_t)(frand() * 360 - 180)};
            SithThing thing;
            memset(&thing, 0, sizeof(thing));
            rdMatrix34 m, back;
            rdMatrix_BuildRotate34(&m, &p);
            thing.orient = m;
            // shrunk by up to what a few hundred steps unfixed do
            float k = (float)(1.0 - frand() * 1e-3);
            rdVector3* v[2] = {&thing.orient.rvec, &thing.orient.lvec};
            for (int n = 0; n < 2; n++)
            {
                v[n]->x *= k;
                v[n]->y *= k;
                v[n]->z *= k;
            }
            rdVector3 q;
            sithDSSThing_ExtractSentAngles(&thing, &q);
            rdMatrix_BuildRotate34(&back, &q);
            float d = MaxDiff(&back, &m);
            if (d > worst)
                worst = d;
        }
        CHECK(worst < 0.003f, "a turn came back off by %g from the angles sent for it", worst);
        printf("100000 turns, shrunk up to 0.1%%: back from the angles sent within %.5f\n", worst);
    }

    printf("%s: %d checks, %d failed\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
