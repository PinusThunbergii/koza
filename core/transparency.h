#ifndef KOZA_TRANSPARENCY_H
#define KOZA_TRANSPARENCY_H

#include "pcm.h"

// Local 48 kHz PCM16 monitor. Zero-initialize and leave disabled on startup.
// Call only on aligned, completed input and writable output blocks.
#if defined(KOZA_MONITOR_CABLE) || defined(KOZA_MONITOR_FAST)
// Isolated microphone trials only. Preserve the 128-sample toggle ramp.
enum { MONITOR_GAIN = 24576, MONITOR_PEAK = 1024, MONITOR_RAMP = 192 };
#else
enum { MONITOR_GAIN = 2048, MONITOR_PEAK = 1024, MONITOR_RAMP = 16 };
#endif

struct transparency {
    int32_t mean_q8;
    int32_t gain_q15;
    bool initialized;
};

// Missing input resets immediately. A user toggle fades over 128 samples.
// The peak bound applies to the microphone contribution only.
static inline void transparency_mix(struct transparency *state, struct stereo out[PCM_BLOCK],
                                    const int16_t mic[PCM_BLOCK], bool enabled) {
    if (!mic) {
        *state = (struct transparency){0};
        return;
    }
    if (!state->initialized) {
        state->mean_q8 = (int32_t)mic[0] * 256;
        state->initialized = true;
    }
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        int32_t delta = (int32_t)mic[i] * 256 - state->mean_q8;
        state->mean_q8 += delta / 128;
        if (enabled && state->gain_q15 < MONITOR_GAIN)
            state->gain_q15 += MONITOR_RAMP;
        if (!enabled && state->gain_q15 > 0)
            state->gain_q15 -= MONITOR_RAMP;
        int32_t add = (delta / 256) * state->gain_q15 / 32768;
        if (add > MONITOR_PEAK)
            add = MONITOR_PEAK;
        if (add < -MONITOR_PEAK)
            add = -MONITOR_PEAK;
        // Use the same headroom on both channels to preserve stereo difference.
        int32_t high = out[i].left > out[i].right ? out[i].left : out[i].right;
        int32_t low = out[i].left < out[i].right ? out[i].left : out[i].right;
        if (add > INT16_MAX - high)
            add = INT16_MAX - high;
        if (add < INT16_MIN - low)
            add = INT16_MIN - low;
        out[i].left = (int16_t)(out[i].left + add);
        out[i].right = (int16_t)(out[i].right + add);
    }
}
#endif
