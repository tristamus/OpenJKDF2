#ifndef _STDMOUSESPIKES_H
#define _STDMOUSESPIKES_H

// Added (kit 249): finding one frame's sudden jump in the mouse's movement
// (stdMouseSpikes.c). Plain C with no engine or SDL parts, so it can be
// tested on its own (packaging/wasm/test/mouse-spikes-test.c).

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STDMOUSESPIKES_HISTORY (16)

typedef struct stdMouseSpikes
{
    uint32_t histMs[STDMOUSESPIKES_HISTORY]; // when each recent frame's movement came, 0: none
    float histSpeed[STDMOUSESPIKES_HISTORY]; // and how fast it was, in pixels a millisecond
    int histNext;
    int bHeld; // a frame's movement is held back
    double heldX;
    double heldY;
    float heldSpeed;
    float heldRef; // the hand's speed before it
    uint32_t heldMs;
    int heldDt;
    double followX; // the movement since
    double followY;
} stdMouseSpikes;

// What stdMouseSpikes_Filter did with a frame's movement.
#define STDMOUSESPIKES_PASSED (0)   // used as it was
#define STDMOUSESPIKES_HELD (1)     // held back, and nothing used
#define STDMOUSESPIKES_KEPT (2)     // a held movement was real, and is added to this frame's
#define STDMOUSESPIKES_LEFT_OUT (3) // a held movement was a jump, and is left out

typedef struct stdMouseSpikesReport
{
    double x; // the held movement
    double y;
    int dtMs; // its frame's time
    float speedBefore; // the hand's fastest in the 50 ms before it, pixels a millisecond
    float speedAfter; // the hand's speed after it
} stdMouseSpikesReport;

void stdMouseSpikes_Reset(stdMouseSpikes* pSpikes);

// One frame's mouse movement in *pX, *pY (pixels), read at nowMs, dtMs after
// the frame before; pageHeight is the page's height in the same pixels.
// Changes *pX, *pY to the movement to use, and fills *pReport (when not
// NULL) on STDMOUSESPIKES_KEPT and STDMOUSESPIKES_LEFT_OUT.
int stdMouseSpikes_Filter(stdMouseSpikes* pSpikes, double* pX, double* pY, uint32_t nowMs, int dtMs, int pageHeight,
                          stdMouseSpikesReport* pReport);

#ifdef __cplusplus
}
#endif

#endif // _STDMOUSESPIKES_H
