#ifndef KOZA_MONITOR_LEVEL_H
#define KOZA_MONITOR_LEVEL_H

#include "monitor_gain.h"
#include "pcm.h"

// Use isolated mono monitor samples before any music.
// No lookahead beyond the completed 1 ms input block.
// An amplitude bound cannot prevent acoustic feedback.
enum { LEVEL_STEP_Q8 = 16, LEVEL_HOLD_MS = 10, LEVEL_SCALE = 36, LEVEL_PEAK = 384 * LEVEL_SCALE };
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
    // Recover by at most 1/16 per ms. Interpolate increases across the block.
    unsigned target = monitor_gain_q8(energy, peak, PCM_BLOCK);
    // A single quiet block can be a zero crossing. Hold the previous gain
    // briefly without raising it. At RMS < 8, even one isolated sample is
    // below 56, so the maximum 6x gain still meets both limits.
    if (energy >= 8u * 8 * PCM_BLOCK) {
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
