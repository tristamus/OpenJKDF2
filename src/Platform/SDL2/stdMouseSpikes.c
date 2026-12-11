#include "stdMouseSpikes.h"

#include <math.h>
#include <string.h>

// Added (kit 249): one sudden jump in the mouse's movement, with any mouse
// lock, raw or not. A player in Chrome on Windows with raw mouse input, in
// fullscreen, saw the view snap up 40-60 degrees and sideways in one frame
// every few minutes, while turning at about 10 degrees a frame, then pulled it
// back by hand (video, 2 Dec 2026). The engine's other jump checks (Window.c)
// only run when the lock isn't raw, so nothing stood in the way. Whether the
// browser or the mouse itself sent it isn't known. A hand doesn't move like
// that: its movement speeds up over several frames and slows down over
// several more, so a fifth of a turn in one frame, between frames of ordinary
// movement, isn't a hand's.
//
// So each frame's mouse movement is compared with the fastest the hand moved
// in the 50 ms before the frame began. Movement of 15% of the page's height or more, at 6
// times that speed or more (or from rest), is held back for the next frames,
// at least 6 ms of them. If the hand goes on the same way at a quarter of that
// speed or more, as it does through a real flick, the held movement was real
// and is put back, a frame late. If not, it was a jump, and is left out. A
// speed is a frame's movement over the frame's time, so the frame after a
// stall, which holds the whole stall's movement, isn't taken for a jump. The
// game reads the mouse every frame, moving or not, so the frames after a held
// movement come whatever the frame rate (a headless browser on beta ran the
// demo at 7 frames a second: a first try that also asked for them within
// 100 ms left out a real flick there), and a hand that stops after it, or
// moves again only after a pause, is slow over that time.
#define STDMOUSESPIKES_FRACTION (0.15f)
#define STDMOUSESPIKES_MIN_PX (40)
#define STDMOUSESPIKES_RATIO (6.0f)
#define STDMOUSESPIKES_RECENT_MS (50)
#define STDMOUSESPIKES_FOLLOW_MS (6)
#define STDMOUSESPIKES_KEEP_SHARE (0.25f)

void stdMouseSpikes_Reset(stdMouseSpikes* pSpikes)
{
    memset(pSpikes, 0, sizeof(*pSpikes));
}

static float stdMouseSpikes_Len(double x, double y)
{
    return sqrtf((float)x * (float)x + (float)y * (float)y);
}

// A frame's time for a speed: a frame read twice counts as 2 ms.
static float stdMouseSpikes_Ms(int ms)
{
    return ms < 2 ? 2.0f : ms > 1000 ? 1000.0f : (float)ms;
}

static void stdMouseSpikes_Note(stdMouseSpikes* pSpikes, uint32_t nowMs, float speed)
{
    pSpikes->histMs[pSpikes->histNext] = nowMs ? nowMs : 1;
    pSpikes->histSpeed[pSpikes->histNext] = speed;
    pSpikes->histNext = (pSpikes->histNext + 1) % STDMOUSESPIKES_HISTORY;
}

int stdMouseSpikes_Filter(stdMouseSpikes* pSpikes, double* pX, double* pY, uint32_t nowMs, int dtMs, int pageHeight,
                          stdMouseSpikesReport* pReport)
{
    double x = *pX;
    double y = *pY;
    float len = stdMouseSpikes_Len(x, y);
    float speed = len / stdMouseSpikes_Ms(dtMs);
    float ref = 0.0f;
    uint32_t sinceMs;
    int floorPx;

    if (pSpikes->bHeld)
    {
        uint32_t elapsed = nowMs - pSpikes->heldMs;
        float followSpeed;
        int bKeep;

        pSpikes->followX += x;
        pSpikes->followY += y;
        stdMouseSpikes_Note(pSpikes, nowMs, speed);
        if (elapsed < STDMOUSESPIKES_FOLLOW_MS)
            return STDMOUSESPIKES_PASSED;
        followSpeed = stdMouseSpikes_Len(pSpikes->followX, pSpikes->followY) / stdMouseSpikes_Ms((int)elapsed);
        bKeep = followSpeed >= pSpikes->heldSpeed * STDMOUSESPIKES_KEEP_SHARE
                && (float)pSpikes->followX * (float)pSpikes->heldX + (float)pSpikes->followY * (float)pSpikes->heldY > 0.0f;
        pSpikes->bHeld = 0;
        if (pReport)
        {
            pReport->x = pSpikes->heldX;
            pReport->y = pSpikes->heldY;
            pReport->dtMs = pSpikes->heldDt;
            pReport->speedBefore = pSpikes->heldRef;
            pReport->speedAfter = followSpeed;
        }
        if (!bKeep)
            return STDMOUSESPIKES_LEFT_OUT;
        *pX += pSpikes->heldX;
        *pY += pSpikes->heldY;
        return STDMOUSESPIKES_KEPT;
    }

    // The hand's speed in the 50 ms before this frame began: after a stall,
    // that's before the stall.
    sinceMs = (uint32_t)(dtMs > 0 ? dtMs : 0) + STDMOUSESPIKES_RECENT_MS;
    for (int i = 0; i < STDMOUSESPIKES_HISTORY; i++)
    {
        if (pSpikes->histMs[i] && nowMs - pSpikes->histMs[i] <= sinceMs
            && pSpikes->histSpeed[i] > ref)
            ref = pSpikes->histSpeed[i];
    }
    floorPx = (int)((float)pageHeight * STDMOUSESPIKES_FRACTION);
    if (floorPx < STDMOUSESPIKES_MIN_PX)
        floorPx = STDMOUSESPIKES_MIN_PX;
    if (len >= (float)floorPx && speed >= ref * STDMOUSESPIKES_RATIO)
    {
        pSpikes->bHeld = 1;
        pSpikes->heldX = x;
        pSpikes->heldY = y;
        pSpikes->heldSpeed = speed;
        pSpikes->heldRef = ref;
        pSpikes->heldMs = nowMs;
        pSpikes->heldDt = dtMs;
        pSpikes->followX = 0;
        pSpikes->followY = 0;
        *pX = 0;
        *pY = 0;
        return STDMOUSESPIKES_HELD;
    }
    stdMouseSpikes_Note(pSpikes, nowMs, speed);
    return STDMOUSESPIKES_PASSED;
}
