// A paper pinwheel on a pin, and the ear that tells blowing from everything
// else. Plain numbers, no console calls (tests/toys/pinwheel.c).
#ifndef TOY_PHYS_PINWHEEL_H
#define TOY_PHYS_PINWHEEL_H

#include <stdbool.h>
#include <stdint.h>

// Angles in radians. Positive is the way a wind from the front turns it: the
// round, closed side of each vane ahead.
typedef struct {
    float a, w;                         // where it stands, 0 .. 2 pi; how fast, radians/s
    float pull;                         // what its heavier side wants, worked out at every fourth step
    float finger, last;                 // where the finger is; where it was when it was asked last
    float past[16];                     // how fast the finger went in the last 16 steps
    unsigned clock;
    bool held, caught;                  // a finger is in its way; it has stopped the vanes and leads them
} wheel_t;
typedef struct {
    float slap;                         // a vane met the finger, at this speed
    int stick;                          // so many vanes went past the stick
    bool turned;                        // it came round once more
} wheel_hit_t;
void wheel_touch(wheel_t *s, float angle);
void wheel_drag(wheel_t *s, float angle);
void wheel_lift(wheel_t *s);
// wind in m/s, positive from the front; gx, gy: gravity in the plane of the wheel, 1 = upright
wheel_hit_t wheel_step(wheel_t *s, float wind, float gx, float gy, float dt);

// Air blown at a microphone rumbles below 100 Hz and is far louder than
// anything heard there; voices and the console's small loudspeakers give
// nothing that deep. A microphone may be deaf to that, so strength alone
// decides as well, unless the sound repeats itself as a voice or a note does.
enum { BLOW_GAIN = 43 };                // the microphone's gain for it: 21.5 dB, as games have it
typedef struct {
    int32_t sum, dc, a, b, c;
    int16_t past[128];                  // without the bass, 43 ms
    uint32_t low, all;                  // sums of squares of this window
    int n, count, heard, sure;
    int keen;                           // set by the owner: 0 normal, 1 keen, 2 dull
    bool on;                            // somebody blows
    float lows, alls, tone;             // smoothed; how much it repeats itself, 0 .. 1
    float usual, loud;                  // what is always there; this window
    float wind;                         // m/s, 0 = nobody blows
} blow_t;
void blow_feed(blow_t *s, const int16_t *pcm, int n);       // 47605 Hz

#endif
