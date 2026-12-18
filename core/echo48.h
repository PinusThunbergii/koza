#ifndef KOZA_ECHO48_H
#define KOZA_ECHO48_H
#include "pcm.h"

// Bench only. Capture the last quarter second of a 1.5 s prompt.
// Repeat it three times with equal gaps. Discard all input during playback.
enum { ECHO48_HALF = 1500, ECHO48_MS = 250, ECHO48_COUNT = PCM_BLOCK * ECHO48_MS };
enum echo48_mode { ECHO48_UNITY, ECHO48_NORMALIZED, ECHO48_COMPARE };
struct echo48 {
    uint64_t energy;
    unsigned next;
    uint16_t peak, gain_q8;
    int16_t samples[ECHO48_COUNT];
};

static inline void echo48_clear(volatile struct echo48 *p) {
    for (unsigned i = 0; i < ECHO48_COUNT; i++)
        p->samples[i] = 0;
    p->next = 0;
    p->energy = 0;
    p->peak = 0;
    p->gain_q8 = 0;
}

// One gain per clip, at most 6x. Leave low-level background alone.
// Target RMS 128 before tapers with a peak ceiling of 384.
static inline unsigned echo48_gain(uint64_t energy, unsigned peak) {
    if (!peak)
        return 256;
    unsigned hi = 384u * 256 / peak;
    if (hi > 1536)
        hi = 1536;
    if (energy < 8u * 8 * ECHO48_COUNT)
        return hi < 256 ? hi : 256;
    unsigned lo = 0;
    while (lo < hi) {
        unsigned mid = (lo + hi + 1) / 2;
        if (energy * mid * mid <= UINT64_C(128) * 128 * ECHO48_COUNT * 256 * 256)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

// Start with zeroed state. On error mute the block and clear before reuse.
// Keep mode fixed for the round. Energy covers raw capture until playback,
// then all replays together. In comparison mode it resets at each replay
// so the caller can report the three levels separately.
static inline bool echo48_process(struct echo48 *p, unsigned phase, struct stereo b[PCM_BLOCK],
                                  enum echo48_mode mode) {
    if (phase >= 2 * ECHO48_HALF || phase != p->next || (unsigned)mode > ECHO48_COMPARE)
        return false;
    if (!phase) {
        p->peak = 0;
        p->energy = 0;
    }
    bool normalize = mode != ECHO48_UNITY;
    if (phase == ECHO48_HALF) {
        p->gain_q8 = (uint16_t)(normalize ? echo48_gain(p->energy, p->peak) : 256);
        p->energy = 0;
    }
    bool play = phase >= ECHO48_HALF && phase % (2 * ECHO48_MS) < ECHO48_MS;
    int scale = 2;
    if (play && mode == ECHO48_COMPARE) {
        if (phase % (2 * ECHO48_MS) == 0)
            p->energy = 0;
        scale += (int)((phase - ECHO48_HALF) / (2 * ECHO48_MS));
    }
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        unsigned at = phase % ECHO48_MS * PCM_BLOCK + i;
        int y = 0;
        if (phase < ECHO48_HALF) {
            int x = b[i].left;
            if (x != b[i].right || x <= -1024 || x >= 1024)
                return false;
            if (phase >= ECHO48_HALF - ECHO48_MS) {
                unsigned mag = (unsigned)(x < 0 ? -x : x);
                if (mag > p->peak)
                    p->peak = (uint16_t)mag;
                p->energy += (unsigned)(x * x);
                p->samples[at] = (int16_t)x;
            }
        } else if (play) {
            int x = p->samples[at];
            if (x <= -1024 || x >= 1024)
                return false;
            if (phase >= 2 * ECHO48_HALF - 2 * ECHO48_MS)
                p->samples[at] = 0;
            y = x * (int)p->gain_q8 / 256;
            if (y <= -1024 || y >= 1024 || (normalize && (y < -384 || y > 384)))
                return false;
            unsigned edge = at < ECHO48_COUNT / 2 ? at : ECHO48_COUNT - 1 - at;
            if (edge < 480)
                y = y * (int)edge / 480;
            // Scale the identical tapered samples by 1, 1.5 and 2.
            // The normalized peak check above bounds the last copy at 768.
            y = y * scale / 2;
            p->energy += (unsigned)(y * y);
        }
        b[i] = (struct stereo){(int16_t)y, (int16_t)y};
    }
    p->next = (phase + 1) % (2 * ECHO48_HALF);
    return true;
}
#endif
