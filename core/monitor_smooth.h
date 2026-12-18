#ifndef KOZA_MONITOR_SMOOTH_H
#define KOZA_MONITOR_SMOOTH_H

#include "monitor_gain.h"
#include "transparency.h"

// Isolated 48 kHz microphone only. Preserve the four fractional bits of
// signed 20-bit input through DC removal and the 3/4 mixer. The staging
// buffer is Q4, never valid for direct publication to the DAC.
static inline bool monitor_smooth_filter(struct transparency *state, struct stereo b[PCM_BLOCK],
                                         const int32_t mic[PCM_BLOCK], bool enabled) {
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        if (mic[i] < -524288 || mic[i] > 524287)
            return false;
        int32_t v = mic[i] * 256;
        if (!state->initialized) {
            state->mean_q8 = v;
            state->initialized = true;
        }
        int32_t delta = v - state->mean_q8;
        state->mean_q8 += delta / 128;
        if (enabled && state->gain_q15 < 24576)
            state->gain_q15 += 192;
        if (!enabled && state->gain_q15 > 0)
            state->gain_q15 -= 192;
        int64_t product = (int64_t)delta * state->gain_q15;
        int32_t x = (int32_t)((product + (product < 0 ? -4194304 : 4194304)) / 8388608);
        if (x > 16384)
            x = 16384;
        if (x < -16384)
            x = -16384;
        b[i] = (struct stereo){(int16_t)x, (int16_t)x};
    }
    return true;
}

enum { SMOOTH_MAX_Q8 = 12 * 256, SMOOTH_WINDOW_MS = 12 };
struct monitor_smooth_level {
    unsigned gain_q8;
    unsigned hold_ms;
    unsigned next;
    uint16_t limits[SMOOTH_WINDOW_MS];
};

// Keep the instantaneous ceiling separate from speech detection. A low
// frequency crest can dominate one block. Never turn the gain back up at
// every zero crossing. A smaller safety ceiling always applies immediately.
static inline bool monitor_smooth_prepare(struct monitor_smooth_level *s,
                                          const struct stereo b[PCM_BLOCK], unsigned *start) {
    unsigned peak = 0;
    uint64_t energy = 0;
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        int x = b[i].left;
        if (x != b[i].right || x <= -16384 || x >= 16384)
            return false;
        unsigned mag = (unsigned)(x < 0 ? -x : x);
        if (mag > peak)
            peak = mag;
        energy += (unsigned)(x * x);
    }
    unsigned limit = monitor_gain_bound_q8(energy, peak, PCM_BLOCK, 0, SMOOTH_MAX_Q8, 128 * 16);
    // A zero slot has never been used. A valid ceiling is always positive.
    s->limits[s->next] = (uint16_t)limit;
    s->next = (s->next + 1) % SMOOTH_WINDOW_MS;
    for (unsigned i = 0; i < SMOOTH_WINDOW_MS; i++)
        if (s->limits[i] && s->limits[i] < limit)
            limit = s->limits[i];
    if (energy >= 48u * 48 * PCM_BLOCK)
        s->hold_ms = 10;
    else if (s->hold_ms)
        s->hold_ms--;
    unsigned target = s->hold_ms ? SMOOTH_MAX_Q8 : 256;
    *start = s->gain_q8;
    if (limit < s->gain_q8) {
        *start = s->gain_q8 = limit;
    } else if (target < s->gain_q8) {
        unsigned drop = s->gain_q8 - target;
        s->gain_q8 -= drop < 128 ? drop : 128;
    } else {
        if (target > limit)
            target = limit;
        unsigned rise = target - s->gain_q8;
        s->gain_q8 += rise > 3 * 256 ? 3 * 256 : rise;
    }
    return true;
}

#endif
