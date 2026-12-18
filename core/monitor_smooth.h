#ifndef KOZA_MONITOR_SMOOTH_H
#define KOZA_MONITOR_SMOOTH_H

#include "monitor_gain.h"
#include "monitor_timing.h"
#include "transparency.h"

// Isolated 48 kHz microphone only. Preserve the four fractional bits of
// signed 20-bit input through DC removal and the 3/4 mixer. The staging
// buffer is Q4, never valid for direct publication to the DAC.
static inline bool monitor_smooth_filter(struct transparency *state,
                                         struct stereo b[MONITOR_FRAMES],
                                         const int32_t mic[MONITOR_FRAMES], bool enabled) {
    for (unsigned i = 0; i < MONITOR_FRAMES; i++) {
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
        // Q8 times Q15, rounded to nearest with ties away from zero.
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

enum {
    SMOOTH_MAX_Q8 = 12 * 256,
    SMOOTH_MIN_RMS_Q4 = 3 * 16,
    SMOOTH_WINDOW_BLOCKS = 12 * MONITOR_BLOCKS_PER_MS
};
struct monitor_smooth_level {
    unsigned gain_q8;
    unsigned hold_blocks;
#ifdef KOZA_MONITOR_SHORT_RELEASE
    unsigned quiet_blocks;
#endif
    unsigned next;
    uint16_t limits[SMOOTH_WINDOW_BLOCKS];
#ifndef KOZA_MONITOR_HALF
    uint64_t tail_energy;
#endif
};

// Keep the instantaneous ceiling separate from speech detection. A low
// frequency crest can dominate one block. Never turn the gain back up at
// every zero crossing. A smaller safety ceiling always applies immediately.
static inline bool monitor_smooth_prepare(struct monitor_smooth_level *s,
                                          const struct stereo b[MONITOR_FRAMES], unsigned *start) {
    unsigned peak = 0;
    uint64_t energy = 0;
#ifndef KOZA_MONITOR_HALF
    uint64_t first_half = 0;
#endif
    for (unsigned i = 0; i < MONITOR_FRAMES; i++) {
        int x = b[i].left;
        if (x != b[i].right || x <= -16384 || x >= 16384)
            return false;
        unsigned mag = (unsigned)(x < 0 ? -x : x);
        if (mag > peak)
            peak = mag;
        energy += (unsigned)(x * x);
#ifndef KOZA_MONITOR_HALF
        if (i + 1 == MONITOR_FRAMES / 2)
            first_half = energy;
#endif
    }
    uint64_t ceiling_energy = energy;
#ifndef KOZA_MONITOR_HALF
    // With one block per ms, a crest may straddle two blocks. Also test
    // the 1 ms window at the half-block offset. Only past samples are used.
    uint64_t across = s->tail_energy + first_half;
    s->tail_energy = energy - first_half;
    if (across > ceiling_energy)
        ceiling_energy = across;
#endif
    unsigned limit =
        monitor_gain_bound_q8(ceiling_energy, peak, MONITOR_FRAMES, 0, SMOOTH_MAX_Q8, 128 * 16);
    // A zero slot has never been used. A valid ceiling is always positive.
    s->limits[s->next] = (uint16_t)limit;
    s->next = (s->next + 1) % SMOOTH_WINDOW_BLOCKS;
    for (unsigned i = 0; i < SMOOTH_WINDOW_BLOCKS; i++)
        if (s->limits[i] && s->limits[i] < limit)
            limit = s->limits[i];
    if (energy >= SMOOTH_MIN_RMS_Q4 * SMOOTH_MIN_RMS_Q4 * MONITOR_FRAMES)
        s->hold_blocks = 10 * MONITOR_BLOCKS_PER_MS;
    else if (s->hold_blocks)
        s->hold_blocks--;
    unsigned decay = 128 / MONITOR_BLOCKS_PER_MS;
#ifdef KOZA_MONITOR_SHORT_RELEASE
    // Keep the hold across zero crossings. A sustained drop below one
    // PCM16 count RMS allows an earlier return to unity without gating.
    if (energy < 16u * 16 * MONITOR_FRAMES) {
        if (s->quiet_blocks < 2 * MONITOR_BLOCKS_PER_MS)
            s->quiet_blocks++;
        if (s->quiet_blocks == 2 * MONITOR_BLOCKS_PER_MS) {
            s->hold_blocks = 0;
            decay = 512 / MONITOR_BLOCKS_PER_MS;
        }
    } else {
        s->quiet_blocks = 0;
    }
#endif
    unsigned target = s->hold_blocks ? SMOOTH_MAX_Q8 : 256;
    *start = s->gain_q8;
    if (limit < s->gain_q8) {
        *start = s->gain_q8 = limit;
    } else if (target < s->gain_q8) {
        unsigned drop = s->gain_q8 - target;
        s->gain_q8 -= drop < decay ? drop : decay;
    } else {
        if (target > limit)
            target = limit;
        unsigned rise = target - s->gain_q8;
        unsigned attack = 3 * 256 / MONITOR_BLOCKS_PER_MS;
        s->gain_q8 += rise > attack ? attack : rise;
    }
    return true;
}

#endif
