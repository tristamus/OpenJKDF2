// Tests for leaving out one frame's sudden jump in the mouse's movement
// (src/Platform/SDL2/stdMouseSpikes.c), on its own, with made-up movement.
// From the top of the source tree:
//
//   cc -std=c11 -O2 -Wall -o mouse-spikes-test packaging/wasm/test/mouse-spikes-test.c
//      src/Platform/SDL2/stdMouseSpikes.c -lm
//   ./mouse-spikes-test

#include "../../../src/Platform/SDL2/stdMouseSpikes.h"

#include <stdio.h>
#include <stdlib.h>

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

#define PAGE_H (1080)

// A run of frames through the filter: what it used, and what it did.
typedef struct Run
{
    stdMouseSpikes spikes;
    uint32_t ms;
    double usedX;
    double usedY;
    double givenX;
    double givenY;
    int held;
    int kept;
    int leftOut;
    stdMouseSpikesReport last;
} Run;

static void start(Run* r)
{
    stdMouseSpikes_Reset(&r->spikes);
    r->ms = 100000;
    r->usedX = r->usedY = r->givenX = r->givenY = 0;
    r->held = r->kept = r->leftOut = 0;
}

static int frame(Run* r, int dtMs, double x, double y)
{
    stdMouseSpikesReport report;
    int result;

    r->ms += (uint32_t)dtMs;
    r->givenX += x;
    r->givenY += y;
    result = stdMouseSpikes_Filter(&r->spikes, &x, &y, r->ms, dtMs, PAGE_H, &report);
    r->usedX += x;
    r->usedY += y;
    if (result == STDMOUSESPIKES_HELD)
        r->held++;
    if (result == STDMOUSESPIKES_KEPT)
        r->kept++;
    if (result == STDMOUSESPIKES_LEFT_OUT)
        r->leftOut++;
    if (result == STDMOUSESPIKES_KEPT || result == STDMOUSESPIKES_LEFT_OUT)
        r->last = report;
    return result;
}

static void frames(Run* r, int n, int dtMs, double x, double y)
{
    for (int i = 0; i < n; i++)
        frame(r, dtMs, x, y);
}

// The video's jump (2 Dec 2026): turning left at about 10 degrees every 33 ms
// (about 3 pixels a millisecond with the player's settings), then one frame
// with the view thrown up about 55 degrees and sideways (about 700 pixels up
// and 380 across), then the hand going on as before.
static void test_video_jump(int dtMs)
{
    Run r;
    int px = -3 * dtMs;

    start(&r);
    frames(&r, 20, dtMs, px, -dtMs / 4);
    CHECK(frame(&r, dtMs, -380, -700) == STDMOUSESPIKES_HELD, "%d ms frames: the jump is held", dtMs);
    frames(&r, 5, dtMs, px, -dtMs / 4);
    CHECK(r.leftOut == 1 && r.kept == 0, "%d ms frames: the jump is left out (left out %d, kept %d)", dtMs, r.leftOut, r.kept);
    CHECK(r.usedX == r.givenX + 380 && r.usedY == r.givenY + 700,
          "%d ms frames: only the hand's movement is used (%g,%g of %g,%g)", dtMs, r.usedX, r.usedY, r.givenX, r.givenY);
    CHECK(r.last.x == -380 && r.last.y == -700, "%d ms frames: the report names the jump", dtMs);
    CHECK(r.last.speedBefore > 2.5f && r.last.speedBefore < 3.5f, "%d ms frames: the hand's speed before (%.2f)",
          dtMs, r.last.speedBefore);
}

// The same jump with the hand at rest before and after it.
static void test_jump_at_rest(void)
{
    Run r;

    start(&r);
    frames(&r, 10, 7, 0, 0);
    frame(&r, 7, 300, -500);
    frames(&r, 10, 7, 0, 0);
    CHECK(r.leftOut == 1 && r.usedX == 0 && r.usedY == 0, "at rest: the jump is left out (%g,%g used)", r.usedX, r.usedY);
}

// A jump, and then the hand turning the other way.
static void test_jump_then_back(void)
{
    Run r;

    start(&r);
    frames(&r, 10, 7, 20, 0);
    frame(&r, 7, 600, 0);
    frames(&r, 10, 7, -20, 0);
    CHECK(r.leftOut == 1 && r.usedX == r.givenX - 600, "a jump then the other way: left out");
}

// A jump with nothing after it for a while: left out when the hand moves again.
static void test_jump_then_late(void)
{
    Run r;

    start(&r);
    frames(&r, 10, 7, 20, 0);
    frame(&r, 7, 600, 0);
    frame(&r, 150, 300, 0); // the hand moves again 150 ms later
    CHECK(r.leftOut == 1 && r.usedX == r.givenX - 600, "a jump then a pause: left out");
}

// A real flick from rest: speeds up over a few frames and slows down over a
// few more. The first big frame may be held, but all of it is used.
static void test_flick_from_rest(int dtMs, int scale)
{
    static const int shape[] = { 30, 90, 180, 260, 300, 260, 180, 90, 30, 10 };
    Run r;

    start(&r);
    frames(&r, 10, dtMs, 0, 0);
    for (int i = 0; i < (int)(sizeof(shape) / sizeof(shape[0])); i++)
        frame(&r, dtMs, shape[i] * scale * dtMs / 7, -shape[i] * scale * dtMs / 14);
    frames(&r, 5, dtMs, 0, 0);
    CHECK(r.leftOut == 0, "flick from rest (%d ms frames, x%d): nothing left out", dtMs, scale);
    CHECK(r.usedX == r.givenX && r.usedY == r.givenY, "flick from rest (%d ms frames, x%d): all of it used (%g,%g of %g,%g)",
          dtMs, scale, r.usedX, r.usedY, r.givenX, r.givenY);
}

// A flick that starts with a single big frame (a hard flick with a fast
// mouse): held a frame, then kept.
static void test_flick_first_frame_big(void)
{
    Run r;

    start(&r);
    frames(&r, 10, 7, 2, 0);
    CHECK(frame(&r, 7, 400, 0) == STDMOUSESPIKES_HELD, "a hard flick's first frame is held");
    CHECK(frame(&r, 7, 600, 0) == STDMOUSESPIKES_KEPT, "and kept with the next");
    frames(&r, 3, 7, 300, 0);
    CHECK(r.usedX == r.givenX, "a hard flick: all of it used");
}

// A hard flick at 7 frames a second (a slow computer, or a headless browser
// running the demo): held a frame, then kept.
static void test_flick_slow_frames(void)
{
    Run r;

    start(&r);
    frames(&r, 10, 135, 2, 0);
    frame(&r, 135, 200, 0);
    frame(&r, 135, 200, 0);
    frame(&r, 135, 100, 0);
    frames(&r, 3, 135, 0, 0);
    CHECK(r.leftOut == 0 && r.usedX == r.givenX, "a flick at 7 fps: all used (left out %d)", r.leftOut);
}

// A short flick at 60 frames a second: one big frame, one smaller, then little.
static void test_short_flick_60(void)
{
    Run r;

    start(&r);
    frames(&r, 10, 17, 3, 0);
    frame(&r, 17, 260, 40);
    frame(&r, 17, 150, 20);
    frame(&r, 17, 20, 0);
    CHECK(r.leftOut == 0 && r.usedX == r.givenX && r.usedY == r.givenY, "a short flick at 60 fps: all used");
}

// A fast mouse turning fast and steadily: every frame big, nothing held
// after the first (from rest), and nothing left out.
static void test_fast_steady(void)
{
    Run r;

    start(&r);
    frames(&r, 200, 7, 400, 30);
    CHECK(r.held <= 1 && r.leftOut == 0 && r.usedX == r.givenX && r.usedY == r.givenY,
          "fast steady turning: only the first frame held, all used (%d held)", r.held);
}

// The game reading the controls twice in some frames: the second read has no
// movement and a time of 0.
static void test_double_reads(void)
{
    Run r;

    start(&r);
    for (int i = 0; i < 100; i++)
    {
        frame(&r, 7, 250, 0);
        frame(&r, 0, 0, 0);
    }
    CHECK(r.held <= 1 && r.leftOut == 0 && r.usedX == r.givenX, "two reads a frame: only the first held, all used (%d held)", r.held);
}

// A stall: the page froze for 300 ms while the hand kept turning, and the
// next frame holds all of that movement. Not a jump.
static void test_stall(void)
{
    Run r;

    start(&r);
    frames(&r, 20, 7, 21, 0);
    CHECK(frame(&r, 300, 900, 0) == STDMOUSESPIKES_PASSED, "the frame after a stall is used straight away");
    frames(&r, 5, 7, 21, 0);
    CHECK(r.held == 0 && r.usedX == r.givenX, "a stall: all used");
}

// Small movement is never held, however sudden.
static void test_small(void)
{
    Run r;

    start(&r);
    frames(&r, 10, 7, 0, 0);
    frame(&r, 7, 150, 0); // under 15% of 1080
    frames(&r, 10, 7, 0, 0);
    CHECK(r.held == 0 && r.usedX == 150, "small sudden movement: used");
}

// Two jumps far apart are each left out, and ordinary turning in between is used.
static void test_two_jumps(void)
{
    Run r;

    start(&r);
    frames(&r, 50, 7, -20, 0);
    frame(&r, 7, 500, 500);
    frames(&r, 50, 7, -20, 0);
    frame(&r, 7, -500, 300);
    frames(&r, 50, 7, -20, 0);
    CHECK(r.leftOut == 2 && r.usedX == -20 * 150 && r.usedY == 0, "two jumps: both left out (%g,%g)", r.usedX, r.usedY);
}

static void test_fractional_motion(void)
{
    Run r;

    start(&r);
    CHECK(frame(&r, 7, 0.25, -0.5) == STDMOUSESPIKES_PASSED
          && r.usedX == 0.25 && r.usedY == -0.5, "small signed movements reach this frame");

    CHECK(frame(&r, 7, 400.5, -200.25) == STDMOUSESPIKES_HELD, "fractional flick held");
    CHECK(frame(&r, 7, 200.25, -100.5) == STDMOUSESPIKES_KEPT
          && r.usedX == r.givenX && r.usedY == r.givenY, "confirmed flick restored exactly");
    CHECK(r.last.x == 400.5 && r.last.y == -200.25, "kept report includes both fractions");

    start(&r);
    CHECK(frame(&r, 7, -400.5, 200.25) == STDMOUSESPIKES_HELD, "fractional jump held");
    CHECK(frame(&r, 7, 0.5, -0.25) == STDMOUSESPIKES_LEFT_OUT
          && r.usedX == 0.5 && r.usedY == -0.25, "jump discarded and following fractions kept");
}

int main(void)
{
    test_video_jump(7);
    test_video_jump(17);
    test_video_jump(4);
    test_jump_at_rest();
    test_jump_then_back();
    test_jump_then_late();
    test_flick_from_rest(7, 1);
    test_flick_from_rest(7, 3);
    test_flick_from_rest(17, 1);
    test_flick_from_rest(4, 2);
    test_flick_first_frame_big();
    test_short_flick_60();
    test_flick_slow_frames();
    test_fast_steady();
    test_double_reads();
    test_stall();
    test_small();
    test_fractional_motion();
    test_two_jumps();
    printf("%d of %d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
