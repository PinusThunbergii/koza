#ifndef KOZA_MONITOR_LEVEL_H
#define KOZA_MONITOR_LEVEL_H

#include "monitor_gain.h"
#include "pcm.h"

// Use isolated mono monitor samples before any music.
// No lookahead beyond the completed 1 ms input block.
// An amplitude bound cannot prevent acoustic feedback.
#ifdef KOZA_MONITOR_FAST
enum { LEVEL_MIN_RMS = 3, LEVEL_MAX_GAIN = 9, LEVEL_STEP_Q8 = 2 * 256 };
#else
enum { LEVEL_MIN_RMS = 8, LEVEL_MAX_GAIN = 6, LEVEL_STEP_Q8 = 16 };
#endif
enum { LEVEL_HOLD_MS = 10, LEVEL_SCALE = 36, LEVEL_PEAK = 384 * LEVEL_SCALE };
// Below threshold, even a single impulse carrying all the energy must
// stay within the peak limit at the previous gain during a hold.
_Static_assert(LEVEL_MIN_RMS * LEVEL_MIN_RMS * PCM_BLOCK * LEVEL_MAX_GAIN * LEVEL_MAX_GAIN <=
                   384 * 384,
               "quiet hold peak");
struct monitor_level {
    unsigned gain_q8;
    unsigned hold_ms;
    bool fault;
};

// Zero-initialize before a run. A bad input latches silence until reset.
// Select a ramp without applying any output scale.
static inline bool monitor_level_prepare(struct monitor_level *state, struct stereo b[PCM_BLOCK],
                                         unsigned *initial) {
    unsigned peak = 0;
    uint32_t energy = 0;
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        int x = b[i].left;
        if (state->fault || x != b[i].right || x <= -1024 || x >= 1024) {
            *state = (struct monitor_level){.fault = true};
            for (unsigned j = 0; j < PCM_BLOCK; j++)
                b[j] = (struct stereo){0};
            return false;
        }
        unsigned mag = (unsigned)(x < 0 ? -x : x);
        if (mag > peak)
            peak = mag;
        energy += (unsigned)(x * x);
    }
    // Attenuate the entire current block immediately on a loud onset.
    // Interpolate gain increases across the block.
    unsigned target =
        monitor_gain_limited_q8(energy, peak, PCM_BLOCK, LEVEL_MIN_RMS, LEVEL_MAX_GAIN * 256);
    // A single quiet block can be a zero crossing. Hold the previous gain briefly.
    if (energy >= LEVEL_MIN_RMS * LEVEL_MIN_RMS * PCM_BLOCK) {
        state->hold_ms = LEVEL_HOLD_MS;
    } else if (state->hold_ms) {
        state->hold_ms--;
        if (state->gain_q8 > target)
            target = state->gain_q8;
    }
    unsigned start = state->gain_q8 < target ? state->gain_q8 : target;
    unsigned rise = target - start;
    if (rise > LEVEL_STEP_Q8)
        rise = LEVEL_STEP_Q8;
    *initial = start;
    state->gain_q8 = start + rise;
    return true;
}

// Closed-output prediction only. Discard the block after measuring it.
static inline bool monitor_level_predict(struct monitor_level *state, struct stereo b[PCM_BLOCK]) {
    unsigned start;
    if (!monitor_level_prepare(state, b, &start))
        return false;
    unsigned rise = state->gain_q8 - start;
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        int gain = (int)(start + rise * (i + 1) / PCM_BLOCK);
        int x = b[i].left;
        // Same rounding as the preferred middle echo (1.5x followed by 24x).
        int y = (x * gain / 256) * 3 / 2 * 24;
        b[i] = (struct stereo){(int16_t)y, (int16_t)y};
    }
    return true;
}
#endif
